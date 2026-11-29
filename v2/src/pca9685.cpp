// Copyright 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

module hal.expander;

import std;

import hal;
import hal.util;

import :pca9685;

namespace hal::expander {
namespace {
// Registers
constexpr hal::byte mode1_register = 0x00;
constexpr hal::byte mode2_register = 0x01;
constexpr hal::byte first_led_register = 0x06;
constexpr hal::byte prescale_register = 0xFE;

// MODE1 bits. The sub addresses and the all call address are left off, and so
// is the external clock, which can't be turned off again without a reset.
constexpr auto restart = hal::bit_mask::from<7>();
constexpr auto auto_increment = hal::bit_mask::from<5>();
constexpr auto sleep_mode = hal::bit_mask::from<4>();

// MODE2 bits
constexpr auto invert_logic = hal::bit_mask::from<4>();
constexpr auto update_on_acknowledge = hal::bit_mask::from<3>();
constexpr auto output_drive = hal::bit_mask::from<2>();
constexpr auto output_enable_pin_state = hal::bit_mask::from<1, 0>();

// A channel's four registers, ON_L, ON_H, OFF_L and OFF_H, hold two 12-bit
// counts. Bit 4 of ON_H holds the output high, and bit 4 of OFF_H holds it low
// and wins over ON_H's.
constexpr hal::byte bytes_per_channel = 4;
constexpr hal::byte full_on_or_off = 0b0001'0000;
constexpr hal::u16 pwm_steps = 4096;

// The oscillator is 25 MHz and drives a 12-bit counter, so the frequency is
// 25 MHz / (4096 * (PRE_SCALE + 1)). The chip can't be set below 3.
constexpr hal::u32 oscillator_hertz = 25'000'000;
constexpr hal::u32 counter_period = 4096;
constexpr hal::byte min_prescale = 3;
constexpr hal::byte max_prescale = 255;

/// The oscillator needs this long after the chip wakes before the outputs are
/// accurate, and before a restart
constexpr auto oscillator_start_time = std::chrono::microseconds(500);

/// The frequency in whole hertz of \`p_prescale\`
constexpr hal::u32 frequency_of(hal::byte p_prescale)
{
  hal::u32 const divider =
    counter_period * (static_cast<hal::u32>(p_prescale) + 1);
  return (oscillator_hertz + (divider / 2)) / divider;
}

/// The PRE_SCALE that makes the frequency nearest to `p_hertz`
constexpr hal::byte prescale_for(hal::u32 p_hertz)
{
  constexpr hal::u32 lowest = frequency_of(max_prescale);
  constexpr hal::u32 highest = frequency_of(min_prescale);
  auto const hertz = std::clamp(p_hertz, lowest, highest);
  // round(oscillator / (4096 * hertz)) - 1
  hal::u32 const divider = counter_period * hertz;
  hal::u32 const rounded = (oscillator_hertz + (divider / 2)) / divider;
  return static_cast<hal::byte>(
    std::clamp<hal::u32>(rounded - 1, min_prescale, max_prescale));
}

/// A duty cycle's four register bytes
std::array<hal::byte, bytes_per_channel> registers_for(
  hal::upercent16 p_duty_cycle)
{
  auto const steps = hal::rescale<hal::u16>(
    hal::scale<hal::u16>{ p_duty_cycle.value(), hal::upercent16::full },
    hal::range<hal::u16>{ 0, pwm_steps });
  if (steps == 0) {
    return { 0, 0, 0, full_on_or_off };
  }
  if (steps == pwm_steps) {
    return { 0, full_on_or_off, 0, 0 };
  }
  auto const count = static_cast<hal::u32>(steps);
  return { 0,
           0,
           static_cast<hal::byte>(count & 0xFFU),
           static_cast<hal::byte>(count >> 8U) };
}
}  // namespace

pca9685::pca9685(hal::ref<hal::i2c> p_i2c,
                 hal::byte p_address,
                 settings const& p_settings)
  : m_i2c(p_i2c)
  , m_address(p_address)
  , m_settings(p_settings)
{
  if (p_address < default_address or p_address > 0b111'1111) {
    throw hal::argument_out_of_domain(this);
  }

  // Also the check that the chip is on the bus
  constexpr std::array prescale_command{ prescale_register };
  m_prescale =
    hal::write_then_read<1>(*m_i2c, m_address, { prescale_command })[0];

  configure(p_settings);
}

void pca9685::configure(settings const& p_settings)
{
  m_settings = p_settings;
  auto const mode2 =
    hal::bit_value<hal::byte>(0)
      .insert<invert_logic>(hal::byte{ p_settings.invert_outputs })
      .insert<update_on_acknowledge>(
        hal::byte{ p_settings.output_changes_on_i2c_acknowledge })
      .insert<output_drive>(hal::byte{ p_settings.totem_pole_output })
      .insert<output_enable_pin_state>(
        static_cast<hal::byte>(p_settings.pin_disabled_state))
      .get();

  // MODE2 first, and each register on its own: the chip may not have
  // auto increment on yet.
  hal::write(*m_i2c, m_address, { std::array{ mode2_register, mode2 } });
  set_sleep(m_settings.sleep);
}

void pca9685::set_sleep(bool p_sleep)
{
  auto const mode1 = hal::bit_value<hal::byte>(0)
                       .set<auto_increment>()
                       .insert<sleep_mode>(hal::byte{ p_sleep })
                       .get();
  hal::write(*m_i2c, m_address, { std::array{ mode1_register, mode1 } });
  if (not p_sleep) {
    wake_up();
  }
}

void pca9685::wake_up()
{
  // The oscillator needs time, then channels that were running when the chip
  // went to sleep start again once RESTART is written. Writing it to a chip
  // that wasn't running does nothing.
  hal::sleep_for(oscillator_start_time);
  auto const mode1 =
    hal::bit_value<hal::byte>(0).set<restart>().set<auto_increment>().get();
  hal::write(*m_i2c, m_address, { std::array{ mode1_register, mode1 } });
}

hal::u8 pca9685::driver_channel_count()
{
  return channel_count;
}

void pca9685::driver_frequency(hal::hertz p_frequency)
{
  auto const hertz = p_frequency.numerical_value_in(hal::hertz::unit);
  auto const prescale = prescale_for(hertz);

  // PRE_SCALE can only be written while the chip sleeps
  set_sleep(true);
  hal::write(*m_i2c, m_address, { std::array{ prescale_register, prescale } });
  m_prescale = prescale;
  set_sleep(m_settings.sleep);
}

hal::hertz pca9685::driver_read_frequency()
{
  return frequency_of(m_prescale) * mp_units::si::unit_symbols::Hz;
}

void pca9685::driver_duty_cycle(hal::u8 p_channel, hal::upercent16 p_duty_cycle)
{
  driver_duty_cycles(p_channel, { &p_duty_cycle, 1 });
}

void pca9685::driver_duty_cycles(hal::u8 p_first,
                                 std::span<hal::upercent16 const> p_duty_cycles)
{
  // The register address, then four bytes for each channel. The chip's auto
  // increment steps through consecutive channels.
  std::array<hal::byte, 1 + (channel_count * bytes_per_channel)> buffer;
  buffer[0] =
    static_cast<hal::byte>(first_led_register + (p_first * bytes_per_channel));

  auto out = buffer.begin() + 1;
  for (auto const duty_cycle : p_duty_cycles) {
    out = std::ranges::copy(registers_for(duty_cycle), out).out;
  }

  hal::write(
    *m_i2c,
    m_address,
    { std::span<hal::byte const>(
      buffer.data(), static_cast<std::size_t>(out - buffer.begin())) });
}
}  // namespace hal::expander
