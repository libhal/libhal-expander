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

export module hal.expander:tla2528;

import std;

import hal;

namespace hal::expander {
/**
 * @brief TLA2528 driver: 8 channel, 12-bit ADC with GPIO, over I2C
 *
 * Each of the chip's eight pins, 0 to 7, is configured on its own as one of:
 *
 * - an analog input, read as a 12-bit sample,
 * - a digital input,
 * - a digital output, push-pull or open-drain.
 *
 * Every pin starts as an analog input. The I2C address is set by resistors on
 * the chip's address pin. The chip has no pull resistors, and the ADC doesn't
 * average (see TODO(#8)).
 *
 * Usage:
 *
 * ```cpp
 * hal::expander::tla2528 tla2528(i2c);
 * tla2528.set_pin_mode(hal::expander::tla2528::pin_mode::output_pin_push_pull,
 *                      7);
 * tla2528.set_output_pin(7, true);
 * auto sample = tla2528.get_adc_reading(0);
 * ```
 *
 * Every function below throws what `hal::i2c::transaction()` throws:
 * `hal::no_such_device` if the chip doesn't acknowledge its address,
 * `hal::broken_pipe`, `hal::io_error`, `hal::timed_out`,
 * `hal::resource_unavailable_try_again` and `hal::device_or_resource_busy`.
 * Each also throws `hal::argument_out_of_domain` for a pin above 7, before it
 * touches the bus.
 */
export class tla2528
{
public:
  /// Address with the address pin tied to ground
  static constexpr hal::byte default_address = 0x10;

  /// The number of pins
  static constexpr hal::byte pin_count = 8;

  /// What a pin does
  enum class pin_mode : hal::byte
  {
    /// Analog input
    adc,
    /// Digital input
    input_pin,
    /// Digital output that only drives low and lets go for high
    output_pin_open_drain,
    /// Digital output that drives high and low
    output_pin_push_pull
  };

  /**
   * @brief Create a driver for a TLA2528
   *
   * Doesn't talk to the chip, which powers up with every pin an analog input
   * and every output low. TODO(#9): reset the chip, for a microcontroller that
   * restarts while the chip stays powered.
   *
   * @param p_i2c - the bus the chip is on. It must outlive the driver.
   * @param p_address - the 7-bit address set by the chip's address pin
   */
  explicit tla2528(hal::ref<hal::i2c> p_i2c [[clang::lifetimebound]],
                   hal::byte p_address = default_address);

  /**
   * @brief Set what a pin does
   *
   * @param p_mode - the new mode
   * @param p_pin - the pin, 0 to 7
   * @throws hal::argument_out_of_domain - if `p_pin` is above 7
   */
  void set_pin_mode(pin_mode p_mode, hal::byte p_pin);

  /**
   * @brief Set the level of a digital output pin
   *
   * The level is kept for pins that aren't outputs, and takes effect when one
   * becomes an output.
   *
   * @param p_pin - the pin, 0 to 7
   * @param p_high - true for high, false for low
   * @throws hal::argument_out_of_domain - if `p_pin` is above 7
   */
  void set_output_pin(hal::byte p_pin, bool p_high);

  /**
   * @brief Set the level of every output pin at once
   *
   * @param p_values - bit N is pin N's level: 1 is high and 0 is low
   */
  void set_output_bus(hal::byte p_values);

  /**
   * @brief Read the level that an output pin was set to
   *
   * @param p_pin - the pin, 0 to 7
   * @return bool - true if the pin's output register is high
   * @throws hal::argument_out_of_domain - if `p_pin` is above 7
   */
  [[nodiscard]] bool get_output_pin_state(hal::byte p_pin);

  /**
   * @brief Read the levels that every output pin was set to
   *
   * @return hal::byte - bit N is pin N's output register
   */
  [[nodiscard]] hal::byte get_output_bus_state();

  /**
   * @brief Read the level on a pin
   *
   * @param p_pin - the pin, 0 to 7
   * @return bool - true if the pin is high. Not meaningful for an analog
   * input.
   * @throws hal::argument_out_of_domain - if `p_pin` is above 7
   */
  [[nodiscard]] bool get_input_pin(hal::byte p_pin);

  /**
   * @brief Read the level on every pin
   *
   * @return hal::byte - bit N is the level on pin N
   */
  [[nodiscard]] hal::byte get_input_bus();

  /**
   * @brief Sample an analog input
   *
   * The 12-bit sample is scaled to 16 bits by repeating its top bits, as
   * `hal::adc16` defines: 0 is 0 and full scale is 0xFFFF. The chip stretches
   * the I2C clock while it converts.
   *
   * @param p_pin - the pin, 0 to 7. It must be an analog input.
   * @return hal::u16 - the sample, from 0 for the chip's ground to 0xFFFF for
   * its supply
   * @throws hal::argument_out_of_domain - if `p_pin` is above 7
   */
  [[nodiscard]] hal::u16 get_adc_reading(hal::byte p_pin);

private:
  void throw_if_invalid_pin(hal::byte p_pin);
  void select_analog_pin(hal::byte p_pin);

  hal::ref<hal::i2c> m_i2c;
  hal::byte m_address;
  /// The pin the chip converts, to skip writing it again. `pin_count` while
  /// unknown.
  hal::byte m_selected_pin = pin_count;
};
}  // namespace hal::expander
