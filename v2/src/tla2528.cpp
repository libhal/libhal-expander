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

module;

// std::lock_guard comes from <mutex>: libc++ built without threads, as on
// bare-metal targets, leaves it out of the std module. That build of <mutex>
// has no std::scoped_lock either, so this file uses std::lock_guard.
#include <mutex>

module hal.expander;

import std;

import hal;
import hal.util;

import :tla2528;

namespace hal::expander::inline v2 {
namespace {
/// The first byte of every command
enum class opcode : hal::byte
{
  single_register_read = 0b0001'0000,
  single_register_write = 0b0000'1000,
  set_bit = 0b0001'1000,
  clear_bit = 0b0010'0000,
};

enum class register_address : hal::byte
{
  pin_cfg = 0x05,
  gpio_cfg = 0x07,
  gpo_drive_cfg = 0x09,
  gpo_value = 0x0B,
  gpi_value = 0x0D,
  channel_sel = 0x11,
};

class registers
{
public:
  registers(hal::i2c& p_i2c, hal::byte p_address)
    : m_i2c(p_i2c)
    , m_address(p_address)
  {
  }

  void write(register_address p_register, hal::byte p_value)
  {
    send(opcode::single_register_write, p_register, p_value);
  }

  /// Sets the bits of `p_register` that are set in `p_bits`, and leaves the
  /// rest
  void set(register_address p_register, hal::byte p_bits)
  {
    send(opcode::set_bit, p_register, p_bits);
  }

  /// Clears the bits of `p_register` that are set in `p_bits`, and leaves the
  /// rest
  void clear(register_address p_register, hal::byte p_bits)
  {
    send(opcode::clear_bit, p_register, p_bits);
  }

  hal::byte read(register_address p_register)
  {
    std::array const command{ static_cast<hal::byte>(
                                opcode::single_register_read),
                              static_cast<hal::byte>(p_register) };
    return hal::write_then_read<1>(m_i2c, m_address, { command })[0];
  }

private:
  void send(opcode p_opcode, register_address p_register, hal::byte p_value)
  {
    std::array const command{ static_cast<hal::byte>(p_opcode),
                              static_cast<hal::byte>(p_register),
                              p_value };
    hal::write(m_i2c, m_address, { command });
  }

  hal::i2c& m_i2c;
  hal::byte m_address;
};
}  // namespace

tla2528::tla2528(hal::ref<hal::i2c> p_i2c,
                 hal::ref<hal::basic_lock> p_lock,
                 hal::byte p_address)
  : m_i2c(p_i2c)
  , m_lock(p_lock)
  , m_address(p_address)
{
}

void tla2528::set_pin_mode(pin_mode p_mode, hal::byte p_pin)
{
  throw_if_invalid_pin(p_pin);
  // NOLINTNEXTLINE(modernize-use-scoped-lock): see the include above
  std::lock_guard const hold(*m_lock);
  throw_if_claimed(p_pin);
  configure_pin(p_mode, p_pin);
}

void tla2528::configure_pin(pin_mode p_mode, hal::byte p_pin)
{
  registers chip(*m_i2c, m_address);
  auto const mask = hal::bit_mask::from(p_pin).value<hal::byte>();

  // PIN_CFG: 0 is an analog input and 1 is a GPIO. GPIO_CFG: 0 is an input
  // and 1 is an output. GPO_DRIVE_CFG: 0 is open-drain and 1 is push-pull. The
  // bit commands leave the other pins alone, and the reserved registers in
  // between untouched.
  switch (p_mode) {
    case pin_mode::adc:
      chip.clear(register_address::pin_cfg, mask);
      break;
    case pin_mode::input_pin:
      chip.set(register_address::pin_cfg, mask);
      chip.clear(register_address::gpio_cfg, mask);
      break;
    case pin_mode::output_pin_open_drain:
    case pin_mode::output_pin_push_pull:
      // The driver type first, so the output never drives the wrong way
      if (p_mode == pin_mode::output_pin_push_pull) {
        chip.set(register_address::gpo_drive_cfg, mask);
      } else {
        chip.clear(register_address::gpo_drive_cfg, mask);
      }
      chip.set(register_address::pin_cfg, mask);
      chip.set(register_address::gpio_cfg, mask);
      break;
  }
}

void tla2528::output_level(hal::byte p_pin, bool p_high)
{
  throw_if_invalid_pin(p_pin);
  // The bit commands change this pin and leave the others, so nothing has to
  // be read or remembered
  registers chip(*m_i2c, m_address);
  auto const mask = hal::bit_mask::from(p_pin).value<hal::byte>();
  if (p_high) {
    chip.set(register_address::gpo_value, mask);
  } else {
    chip.clear(register_address::gpo_value, mask);
  }
}

void tla2528::output_levels(hal::byte p_values)
{
  registers(*m_i2c, m_address).write(register_address::gpo_value, p_values);
}

bool tla2528::output_level(hal::byte p_pin)
{
  throw_if_invalid_pin(p_pin);
  return hal::bit_extract(hal::bit_mask::from(p_pin), output_levels()) != 0;
}

hal::byte tla2528::output_levels()
{
  return registers(*m_i2c, m_address).read(register_address::gpo_value);
}

bool tla2528::input_level(hal::byte p_pin)
{
  throw_if_invalid_pin(p_pin);
  return hal::bit_extract(hal::bit_mask::from(p_pin), input_levels()) != 0;
}

hal::byte tla2528::input_levels()
{
  return registers(*m_i2c, m_address).read(register_address::gpi_value);
}

hal::upercent16 tla2528::adc_reading(hal::byte p_pin)
{
  throw_if_invalid_pin(p_pin);
  // NOLINTNEXTLINE(modernize-use-scoped-lock): see the include above
  std::lock_guard const hold(*m_lock);
  registers(*m_i2c, m_address).write(register_address::channel_sel, p_pin);

  // TODO(#8): look into averaging
  // Reading the chip starts a conversion in manual mode and returns it: the
  // top 8 bits, then the bottom 4 bits followed by four zeros.
  auto const data = hal::read<2>(*m_i2c, m_address);
  auto const high = static_cast<hal::u32>(data[0]);
  auto const low = static_cast<hal::u32>(data[1]);
  auto const sample = (high << 4U) | (low >> 4U);

  // Repeat the sample's top bits below it, to fill 16 bits
  return hal::upercent16(
    static_cast<hal::u16>((sample << 4U) | (sample >> 8U)));
}

void tla2528::throw_if_invalid_pin(hal::byte p_pin)
{
  if (p_pin >= pin_count) {
    throw hal::argument_out_of_domain(this);
  }
}

void tla2528::throw_if_claimed(hal::byte p_pin)
{
  if ((m_claimed & (1U << p_pin)) != 0) {
    throw hal::device_or_resource_busy(this);
  }
}

void tla2528::claim(pin_mode p_mode, hal::byte p_pin)
{
  throw_if_invalid_pin(p_pin);
  // NOLINTNEXTLINE(modernize-use-scoped-lock): see the include above
  std::lock_guard const hold(*m_lock);
  throw_if_claimed(p_pin);
  configure_pin(p_mode, p_pin);
  m_claimed |= (1U << p_pin);
}

void tla2528::release(hal::byte p_pin)
{
  // NOLINTNEXTLINE(modernize-use-scoped-lock): see the include above
  std::lock_guard const hold(*m_lock);
  m_claimed &= static_cast<hal::byte>(~(1U << p_pin));
}

tla2528::adc::adc(hal::ref<tla2528> p_chip, hal::byte p_pin)
  : m_chip(p_chip)
  , m_pin(p_pin)
{
  m_chip->claim(pin_mode::adc, p_pin);
}

tla2528::adc::~adc()
{
  m_chip->release(m_pin);
}

hal::upercent16 tla2528::adc::driver_read()
{
  return m_chip->adc_reading(m_pin);
}

namespace {
void throw_if_resistor(hal::pin_settings const& p_settings, void const* p_pin)
{
  if (p_settings.resistor != hal::pin_resistor::none) {
    throw hal::operation_not_supported(p_pin);
  }
}
}  // namespace

tla2528::input_pin::input_pin(hal::ref<tla2528> p_chip,
                              hal::byte p_pin,
                              hal::pin_settings const& p_settings)
  : m_chip(p_chip)
  , m_pin(p_pin)
{
  throw_if_resistor(p_settings, this);
  m_chip->claim(pin_mode::input_pin, p_pin);
}

tla2528::input_pin::~input_pin()
{
  m_chip->release(m_pin);
}

void tla2528::input_pin::driver_configure(hal::pin_settings const& p_settings)
{
  throw_if_resistor(p_settings, this);
}

bool tla2528::input_pin::driver_level()
{
  return m_chip->input_level(m_pin);
}

tla2528::output_pin::output_pin(hal::ref<tla2528> p_chip,
                                hal::byte p_pin,
                                hal::pin_settings const& p_settings)
  : m_chip(p_chip)
  , m_pin(p_pin)
{
  throw_if_resistor(p_settings, this);
  m_chip->claim(p_settings.open_drain ? pin_mode::output_pin_open_drain
                                      : pin_mode::output_pin_push_pull,
                p_pin);
}

tla2528::output_pin::~output_pin()
{
  m_chip->release(m_pin);
}

void tla2528::output_pin::driver_configure(hal::pin_settings const& p_settings)
{
  throw_if_resistor(p_settings, this);
  m_chip->configure_pin(p_settings.open_drain ? pin_mode::output_pin_open_drain
                                              : pin_mode::output_pin_push_pull,
                        m_pin);
}

bool tla2528::output_pin::driver_level()
{
  auto const drive = registers(*m_chip->m_i2c, m_chip->m_address)
                       .read(register_address::gpo_drive_cfg);
  if ((drive & (1U << m_pin)) == 0) {
    return m_chip->input_level(m_pin);
  }
  return m_chip->output_level(m_pin);
}

void tla2528::output_pin::driver_level(bool p_high)
{
  m_chip->output_level(m_pin, p_high);
}
}  // namespace hal::expander::inline v2
