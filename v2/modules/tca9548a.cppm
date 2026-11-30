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
import scatter_span;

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
 * An `i2c` adapter acquires one or more ports and implements `hal::i2c`,
 * selecting those ports before forwarding a transaction to the upstream bus:
 *
 * ```cpp
 * hal::expander::tca9548a::i2c bus2(mux, 0b0000'0100);
 * // Pass bus2 to a device driver in place of the upstream I2C bus.
 * ```
 * Serialize access to the mux and all its I2C adapters: selecting ports and
 * forwarding a transaction must happen together. Only this object may write
 * the mux control register. After an external reset, call `set_ports()` to
 * restore a known selection before using an adapter.
 */
export class tca9548a final
{
public:
  /**
   * @brief An I2C bus through an exclusively acquired set of downstream ports
   *
   * Construction reserves ports without bus traffic. Destruction releases the
   * reservation without changing the hardware selection. The mux must outlive
   * the adapter, and the adapter must outlive drivers that refer to it.
   * Devices on ports in the same adapter must have distinct addresses.
   */
  class i2c final : public hal::i2c
  {
  public:
    /**
     * @brief Acquire one or more downstream ports as an I2C bus
     *
     * @param p_mux - the mux that owns the ports
     * @param p_ports - bit N acquires downstream port N
     * @throws hal::argument_out_of_domain - if no ports are requested
     * @throws hal::device_or_resource_busy - if any requested port is acquired
     */
    explicit i2c(hal::ref<tca9548a> p_mux [[clang::lifetimebound]],
                 hal::byte p_ports);
    /// Release the acquired ports without performing I2C transactions.
    // The interface's destructor is protected and not virtual, and this class
    // has the same name, so clang-tidy reads this as hiding it. It doesn't.
    // NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method)
    ~i2c();

    /// I2C adapters have unique ownership of their port reservations.
    i2c(i2c const&) = delete;
    /// I2C adapters have unique ownership of their port reservations.
    i2c& operator=(i2c const&) = delete;
    /// I2C adapters keep a stable address for drivers that refer to them.
    i2c(i2c&&) = delete;
    /// I2C adapters keep a stable address for drivers that refer to them.
    i2c& operator=(i2c&&) = delete;

  private:
    void driver_transaction(hal::byte p_address,
                            mem::scatter_span<hal::byte const> p_data_out,
                            mem::scatter_span<hal::byte> p_data_in) override;

    hal::ref<tca9548a> m_mux;
    hal::byte m_ports;
  };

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

  /// A mux has unique ownership of its reservation and selection state.
  tca9548a(tca9548a const&) = delete;
  /// A mux has unique ownership of its reservation and selection state.
  tca9548a& operator=(tca9548a const&) = delete;
  /// A mux keeps a stable address for I2C adapters that refer to it.
  tca9548a(tca9548a&&) = delete;
  /// A mux keeps a stable address for I2C adapters that refer to it.
  tca9548a& operator=(tca9548a&&) = delete;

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
  // Zero also invalidates the cache: I2C adapters always have a nonzero mask.
  hal::byte m_selected_ports = 0;
  hal::byte m_acquired_ports = 0;
};
}  // namespace hal::expander
