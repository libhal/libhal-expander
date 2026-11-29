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

export module hal.expander:tca9548a;

import std;

import hal;

namespace hal::expander {
/**
 * @brief TCA9548A driver: 8 channel I2C multiplexer
 *
 * The TCA9548A sits on an upstream I2C bus and connects it to any combination
 * of its eight downstream buses. A downstream bus is connected, or not, by one
 * bit of the device's control register. Devices on a bus that isn't connected
 * can't be reached, which lets several devices with the same address share one
 * upstream bus.
 *
 * Usage:
 *
 * ```cpp
 * hal::expander::tca9548a mux(i2c);
 * mux.set_ports(0b0000'0100);  // connect only downstream bus 2
 * // ... talk to the device behind port 2 over `i2c`
 * ```
 *
 * The driver doesn't switch ports on behalf of other drivers: the application
 * decides which ports are connected before it talks to a device behind them.
 */
export class tca9548a
{
public:
  /// Address with all three address pins (A0 to A2) tied to ground
  static constexpr hal::byte default_address = 0b111'0000;

  /**
   * @brief Create a driver for a TCA9548A
   *
   * Doesn't talk to the device. The mux powers up with every downstream bus
   * disconnected, and keeps whatever the control register held if the
   * microcontroller was reset on its own.
   *
   * @param p_i2c - the upstream bus. It must outlive the driver.
   * @param p_address - the 7-bit address set by the address pins: 0x70 to 0x77.
   * The three low bits are the levels of A2, A1 and A0.
   * @throws hal::argument_out_of_domain - if `p_address` isn't in the range
   * 0x70 to 0x77.
   */
  explicit tca9548a(hal::ref<hal::i2c> p_i2c [[clang::lifetimebound]],
                    hal::byte p_address = default_address);

  /**
   * @brief Connect or disconnect the downstream buses
   *
   * Writes the control register. A set bit connects the downstream bus with
   * that number to the upstream bus; a clear bit disconnects it. Any
   * combination can be connected at once, but devices on connected buses must
   * not share an address.
   *
   * @param p_ports - bit N is downstream bus N
   * @throws hal::no_such_device - if the mux doesn't acknowledge its address.
   * @throws hal::broken_pipe - if the mux doesn't acknowledge the data byte.
   * @throws hal::io_error - on an I2C bus error.
   * @throws hal::timed_out - if the transaction doesn't finish in time.
   * @throws hal::resource_unavailable_try_again - if the bus is busy or
   * arbitration is lost.
   * @throws hal::device_or_resource_busy - if another transaction on the
   * upstream bus is still running.
   */
  void set_ports(std::bitset<8> p_ports);

  /**
   * @brief Read which downstream buses are connected
   *
   * @return std::bitset<8> - bit N is set when downstream bus N is connected
   * @throws hal::no_such_device - if the mux doesn't acknowledge its address.
   * @throws hal::io_error - on an I2C bus error.
   * @throws hal::timed_out - if the transaction doesn't finish in time.
   * @throws hal::resource_unavailable_try_again - if the bus is busy or
   * arbitration is lost.
   * @throws hal::device_or_resource_busy - if another transaction on the
   * upstream bus is still running.
   */
  [[nodiscard]] std::bitset<8> get_ports_status();

private:
  hal::ref<hal::i2c> m_i2c;
  hal::byte m_address;
};
}  // namespace hal::expander
