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

export module hal.expander:pca9685;

import std;

import hal;

namespace hal::expander::inline v2 {
// TODO(#69): Remove the warning below once this is tested on hardware.
/**
 * @brief PCA9685 driver: 16 channel, 12-bit PWM generator over I2C
 *
 * @warning Not tested on hardware yet. It passes its unit tests, but nobody
 * has run it on a real chip.
 *
 * Implements `hal::pwm16`. Its sixteen channels, 0 to 15, are the chip's
 * LED0 to LED15 outputs.
 *
 * - One frequency for every channel: 24 Hz to 1526 Hz, from the chip's 25 MHz
 *   oscillator. The chip powers up at about 200 Hz.
 * - 12-bit duty cycle. A `hal::upercent16` uses the upper 12 bits for 4096
 *   steps. 0% holds the output low and 100% holds it high, with no glitch.
 * - Every output starts low. Whether it is pushed or pulled, inverted, or
 *   goes high-impedance when the OE pin is high, is set by `settings`.
 *
 * Usage:
 *
 * ```cpp
 * hal::expander::pca9685 pca9685(i2c);
 * using namespace mp_units::si::unit_symbols;
 * pca9685.frequency(50 * Hz);
 * pca9685.channels()[0].duty_cycle(0.075f);  // 7.5%
 * ```
 *
 * Setting several channels together is one I2C transaction, and with the
 * default settings the chip applies them all at its next STOP, so they change
 * in the same PWM period:
 *
 * ```cpp
 * std::array<hal::upercent16, 3> phases{ 0.0f, 0.33f, 0.66f };
 * pca9685.channels().subspan(4, 3).duty_cycles(phases);
 * ```
 *
 * @pre A waiter provider is installed (see `hal::set_waiter_provider()`): the
 * chip's oscillator needs up to 500 us to start after it wakes, and the driver
 * sleeps through it with `hal::sleep_for()`.
 */
export class pca9685 final : public hal::pwm16
{
public:
  /**
   * @brief What the outputs do while the OE pin is high (outputs disabled)
   */
  enum class disabled_pin_state : hal::byte
  {
    /// Every output is low
    set_low = 0b00,
    /// Every output is high. If the outputs are open collector, which is
    /// `totem_pole_output = false`, they are high-impedance instead.
    set_high = 0b01,
    /// Every output is high-impedance
    set_high_z = 0b10,
  };

  /**
   * @brief Chip settings that the PWM interface doesn't cover
   */
  struct settings
  {
    /// Invert every output
    bool invert_outputs = false;
    /// Apply new duty cycles when the chip acknowledges the last byte of a
    /// channel (4 bytes) instead of at the STOP that ends the transaction.
    /// Leave it off so that setting several channels in one call changes them
    /// together.
    bool output_changes_on_i2c_acknowledge = false;
    /// Drive the outputs both high and low (totem pole). If false, they are
    /// open collector.
    bool totem_pole_output = true;
    /// Put the chip to sleep, which turns its oscillator and every output off
    bool sleep = false;
    /// What the outputs do while the OE pin is high
    disabled_pin_state pin_disabled_state = disabled_pin_state::set_low;
  };

  /// The number of PWM outputs
  static constexpr hal::byte channel_count = 16;

  /// Address with all six address pins (A0 to A5) tied to ground
  static constexpr hal::byte default_address = 0b100'0000;

  /// The fastest I2C clock the chip supports (datasheet, "Dynamic
  /// characteristics")
  static constexpr hal::hertz max_clock_rate = 1'000'000 * mp_units::si::hertz;
  /// The chip can't stretch the I2C clock, because its SCL pin is only an input
  /// (datasheet, "Pin description").
  static constexpr hal::time_duration max_clock_stretch =
    hal::time_duration::zero();

  /**
   * @brief Create a driver for a PCA9685 and configure the chip
   *
   * Writes the chip's mode registers. If `p_settings`
   * doesn't ask for sleep, the chip wakes, which takes 500 us.
   *
   * @param p_i2c - the bus the chip is on. It must outlive the driver.
   * @param p_address - the 7-bit address, 0b100'0000 to 0b111'1111, set by the
   * address pins A0 to A5: 0b100'0000 with all of them tied to ground.
   * @param p_settings - the starting settings
   * @throws hal::argument_out_of_domain - if `p_address` isn't in range. The
   * addresses below 0b100'0000 include the chip's reserved ones.
   * @throws hal::no_such_device - if the chip doesn't acknowledge its address.
   * @throws hal::broken_pipe - if the chip stops acknowledging bytes.
   * @throws hal::io_error - on an I2C bus error.
   * @throws hal::timed_out - if a transaction doesn't finish in time.
   * @throws hal::resource_unavailable_try_again - if the bus is busy or
   * arbitration is lost.
   * @throws hal::device_or_resource_busy - if another transaction on the bus
   * is still running.
   */
  pca9685(hal::ref<hal::i2c> p_i2c [[clang::lifetimebound]],
          hal::byte p_address,
          settings const& p_settings);

  /// Construct with default chip settings.
  explicit pca9685(hal::ref<hal::i2c> p_i2c [[clang::lifetimebound]],
                   hal::byte p_address = default_address);

  /**
   * @brief Change the chip's settings
   *
   * The mode registers are written directly. Waking the chip takes 500 us.
   *
   * @param p_settings - the settings to use from now on
   * @throws hal::no_such_device - if the chip doesn't acknowledge its address.
   * @throws hal::broken_pipe - if the chip stops acknowledging bytes.
   * @throws hal::io_error - on an I2C bus error.
   * @throws hal::timed_out - if a transaction doesn't finish in time.
   * @throws hal::resource_unavailable_try_again - if the bus is busy or
   * arbitration is lost.
   * @throws hal::device_or_resource_busy - if another transaction on the bus
   * is still running.
   */
  void configure(settings const& p_settings);

private:
  hal::u8 driver_channel_count() override;
  void driver_frequency(hal::hertz p_frequency) override;
  hal::hertz driver_frequency() override;
  void driver_duty_cycle(hal::u8 p_channel,
                         hal::upercent16 p_duty_cycle) override;
  void driver_duty_cycles(
    hal::u8 p_first,
    std::span<hal::upercent16 const> p_duty_cycles) override;

  /// Writes MODE1, and waits for the oscillator if the chip is waking
  void set_sleep(bool p_sleep);
  /// Waits for the oscillator, then restarts any channels that were running
  void wake_up();

  hal::ref<hal::i2c> m_i2c;
  hal::byte m_address;
};
}  // namespace hal::expander::inline v2
