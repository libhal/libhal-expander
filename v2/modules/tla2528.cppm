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
 * The pins can also be used through the generic interfaces: `tla2528::adc` is a
 * `hal::adc16`, and `tla2528::input_pin` and `tla2528::output_pin` are a
 * `hal::input_pin` and a `hal::output_pin`. Each is built from the chip and a
 * pin, sets the pin's mode, and holds the pin until it is destroyed. A pin
 * can't be held by two at once, or used with `set_pin_mode()` while held:
 *
 * ```cpp
 * hal::expander::tla2528 chip(i2c);
 * hal::expander::tla2528::adc sensor(chip, 0);
 * hal::expander::tla2528::output_pin led(chip, 7);
 * led.level(sensor.read() > 0x8000);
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
   * @throws hal::device_or_resource_busy - if an `adc`, `input_pin` or
   * `output_pin` holds the pin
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

  /**
   * @brief One analog input pin of a TLA2528, as a `hal::adc16`
   *
   * Sets the pin to an analog input, and holds it until destroyed.
   */
  class adc final : public hal::adc16
  {
  public:
    /**
     * @brief Make a pin an analog input
     *
     * @param p_chip - the chip. It must outlive the adc.
     * @param p_pin - the pin, 0 to 7
     * @throws hal::argument_out_of_domain - if `p_pin` is above 7
     * @throws hal::device_or_resource_busy - if another `adc`, `input_pin` or
     * `output_pin` holds the pin
     */
    adc(hal::ref<tla2528> p_chip [[clang::lifetimebound]], hal::byte p_pin);
    adc(adc const&) = delete;
    adc& operator=(adc const&) = delete;
    adc(adc&&) = delete;
    adc& operator=(adc&&) = delete;
    ~adc();

  private:
    hal::u16 driver_read() override;

    hal::ref<tla2528> m_chip;
    hal::byte m_pin;
  };

  /**
   * @brief One digital input pin of a TLA2528, as a `hal::input_pin`
   *
   * Sets the pin to a digital input, and holds it until destroyed. The chip
   * has no pull resistors.
   */
  class input_pin final : public hal::input_pin
  {
  public:
    /**
     * @brief Make a pin a digital input
     *
     * @param p_chip - the chip. It must outlive the pin.
     * @param p_pin - the pin, 0 to 7
     * @param p_settings - the resistor must be `hal::pin_resistor::none`
     * @throws hal::operation_not_supported - if the settings ask for a pull
     * resistor
     * @throws hal::argument_out_of_domain - if `p_pin` is above 7
     * @throws hal::device_or_resource_busy - if another `adc`, `input_pin` or
     * `output_pin` holds the pin
     */
    input_pin(hal::ref<tla2528> p_chip [[clang::lifetimebound]],
              hal::byte p_pin,
              hal::pin_settings const& p_settings = {
                .resistor = hal::pin_resistor::none });
    input_pin(input_pin const&) = delete;
    input_pin& operator=(input_pin const&) = delete;
    input_pin(input_pin&&) = delete;
    input_pin& operator=(input_pin&&) = delete;
    // The interface's destructor is protected and not virtual, and this class
    // has the same name, so clang-tidy reads this as hiding it. It doesn't.
    // NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method)
    ~input_pin();

  private:
    void driver_configure(hal::pin_settings const& p_settings) override;
    bool driver_level() override;

    hal::ref<tla2528> m_chip;
    hal::byte m_pin;
  };

  /**
   * @brief One digital output pin of a TLA2528, as a `hal::output_pin`
   *
   * Sets the pin to a digital output, and holds it until destroyed. The pin
   * is push-pull unless `open_drain` is set. The chip has no pull resistors.
   *
   * `level()` returns the last level set when the pin is push-pull, which
   * costs no I2C transaction, and reads the level on the pin when it is
   * open-drain. The level a push-pull pin starts at is the one in the chip's
   * output register when the pin is made, which the constructor reads.
   */
  class output_pin final : public hal::output_pin
  {
  public:
    /**
     * @brief Make a pin a digital output
     *
     * @param p_chip - the chip. It must outlive the pin.
     * @param p_pin - the pin, 0 to 7
     * @param p_settings - the resistor must be `hal::pin_resistor::none`
     * @throws hal::operation_not_supported - if the settings ask for a pull
     * resistor
     * @throws hal::argument_out_of_domain - if `p_pin` is above 7
     * @throws hal::device_or_resource_busy - if another `adc`, `input_pin` or
     * `output_pin` holds the pin
     */
    output_pin(hal::ref<tla2528> p_chip [[clang::lifetimebound]],
               hal::byte p_pin,
               hal::pin_settings const& p_settings = {
                 .resistor = hal::pin_resistor::none });
    output_pin(output_pin const&) = delete;
    output_pin& operator=(output_pin const&) = delete;
    output_pin(output_pin&&) = delete;
    output_pin& operator=(output_pin&&) = delete;
    // The interface's destructor is protected and not virtual, and this class
    // has the same name, so clang-tidy reads this as hiding it. It doesn't.
    // NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method)
    ~output_pin();

  private:
    void driver_configure(hal::pin_settings const& p_settings) override;
    bool driver_level() override;
    void driver_level(bool p_high) override;

    hal::ref<tla2528> m_chip;
    hal::byte m_pin;
    bool m_open_drain = false;
    /// The level this pin last set, or had when it was made
    bool m_level = false;
  };

private:
  void throw_if_invalid_pin(hal::byte p_pin);
  void throw_if_claimed(hal::byte p_pin);
  void claim(hal::byte p_pin);
  void release(hal::byte p_pin);
  void configure_pin(pin_mode p_mode, hal::byte p_pin);
  void select_analog_pin(hal::byte p_pin);

  hal::ref<hal::i2c> m_i2c;
  hal::byte m_address;
  /// The pin the chip converts, to skip writing it again. `pin_count` while
  /// unknown.
  hal::byte m_selected_pin = pin_count;
  /// The pins that an `adc`, `input_pin` or `output_pin` holds, one bit each
  hal::byte m_claimed = 0;
};
}  // namespace hal::expander
