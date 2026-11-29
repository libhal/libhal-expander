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

#include <boost/ut.hpp>

import std;

import hal;
import hal.expander;
import test_expander;

namespace {
using bytes = std::vector<hal::byte>;
using pin_mode = hal::expander::tla2528::pin_mode;

constexpr hal::byte address = hal::expander::tla2528::default_address;

// Opcodes
constexpr hal::byte read_register = 0x10;
constexpr hal::byte write_register = 0x08;
constexpr hal::byte set_bits = 0x18;
constexpr hal::byte clear_bits = 0x20;

// Registers
constexpr hal::byte pin_cfg = 0x05;
constexpr hal::byte gpio_cfg = 0x07;
constexpr hal::byte gpo_drive_cfg = 0x09;
constexpr hal::byte gpo_value = 0x0B;
constexpr hal::byte gpi_value = 0x0D;
constexpr hal::byte channel_sel = 0x11;

/// What a call put on the wire, and how much it read
struct wire
{
  bytes written;
  std::size_t read_size;
};

std::vector<wire> wires(test::fake_i2c const& p_i2c)
{
  std::vector<wire> result;
  for (auto const& call : p_i2c.calls) {
    // A call to any other address shows up as an extra marker entry
    if (call.address != address) {
      result.push_back({ .written = { 0xFF }, .read_size = 0 });
    }
    result.push_back({ .written = call.written, .read_size = call.read_size });
  }
  return result;
}

bool operator==(wire const& p_left, wire const& p_right)
{
  return (p_left.written == p_right.written) and
         (p_left.read_size == p_right.read_size);
}

wire writes(bytes p_bytes)
{
  return { .written = std::move(p_bytes), .read_size = 0 };
}

void constructor_test()
{
  using namespace boost::ut;

  "tla2528() doesn't touch the bus"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise
    hal::expander::tla2528 tla2528(i2c);

    // Verify
    expect(that % true == i2c.calls.empty());
  };
}

void set_pin_mode_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "set_pin_mode(adc) clears the pin's GPIO bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    chip.set_pin_mode(pin_mode::adc, 2);

    // Verify
    expect(wires(i2c) == std::vector{ writes({ clear_bits, pin_cfg, 0b100 }) });
  };

  "set_pin_mode(input_pin) makes the pin a GPIO input"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    chip.set_pin_mode(pin_mode::input_pin, 7);

    // Verify
    expect(wires(i2c) == std::vector{ writes({ set_bits, pin_cfg, 0x80 }),
                                      writes({ clear_bits, gpio_cfg, 0x80 }) });
  };

  "set_pin_mode(output_pin_push_pull) sets the drive, then the output"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      tla2528 chip(i2c);

      // Exercise
      chip.set_pin_mode(pin_mode::output_pin_push_pull, 0);

      // Verify
      expect(wires(i2c) == std::vector{ writes({ set_bits, gpo_drive_cfg, 1 }),
                                        writes({ set_bits, pin_cfg, 1 }),
                                        writes({ set_bits, gpio_cfg, 1 }) });
    };

  "set_pin_mode(output_pin_open_drain) clears the drive bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    chip.set_pin_mode(pin_mode::output_pin_open_drain, 3);

    // Verify
    expect(wires(i2c) == std::vector{ writes({ clear_bits, gpo_drive_cfg, 8 }),
                                      writes({ set_bits, pin_cfg, 8 }),
                                      writes({ set_bits, gpio_cfg, 8 }) });
  };

  "set_pin_mode() throws above pin 7 and doesn't touch the bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise and verify
    expect(throws<hal::argument_out_of_domain>(
      [&] { chip.set_pin_mode(pin_mode::adc, 8); }));
    expect(that % true == i2c.calls.empty());
  };
}

void output_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "set_output_pin() changes one pin with the set and clear bit commands"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      tla2528 chip(i2c);

      // Exercise
      chip.set_output_pin(0, true);
      chip.set_output_pin(5, true);
      chip.set_output_pin(0, false);

      // Verify: nothing is read, and no pin's level is written but the one
      expect(wires(i2c) ==
             std::vector{ writes({ set_bits, gpo_value, 0x01 }),
                          writes({ set_bits, gpo_value, 0x20 }),
                          writes({ clear_bits, gpo_value, 0x01 }) });
    };

  "set_output_bus() writes every level in one register write"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    chip.set_output_bus(0b1010'0000);

    // Verify
    expect(wires(i2c) ==
           std::vector{ writes({ write_register, gpo_value, 0b1010'0000 }) });
  };

  "set_output_pin() throws above pin 7 and doesn't touch the bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise and verify
    expect(throws<hal::argument_out_of_domain>(
      [&] { chip.set_output_pin(8, true); }));
    expect(that % true == i2c.calls.empty());
  };

  "get_output_bus_state() reads GPO_VALUE with a two byte command"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0100'0001 };
    tla2528 chip(i2c);

    // Exercise
    auto const levels = chip.get_output_bus_state();

    // Verify
    expect(that % 0b0100'0001 == levels);
    expect(wires(i2c) ==
           std::vector{
             wire{ .written = { read_register, gpo_value }, .read_size = 1 } });
  };

  "get_output_pin_state() picks one bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0100'0001, 0b0100'0001, 0b0100'0001 };
    tla2528 chip(i2c);

    // Exercise and verify
    expect(that % true == chip.get_output_pin_state(0));
    expect(that % false == chip.get_output_pin_state(1));
    expect(that % true == chip.get_output_pin_state(6));
  };
}

void input_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "get_input_bus() reads GPI_VALUE with a two byte command"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0xA5 };
    tla2528 chip(i2c);

    // Exercise
    auto const levels = chip.get_input_bus();

    // Verify
    expect(that % 0xA5 == levels);
    expect(wires(i2c) ==
           std::vector{
             wire{ .written = { read_register, gpi_value }, .read_size = 1 } });
  };

  "get_input_pin() picks one bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0x80, 0x80 };
    tla2528 chip(i2c);

    // Exercise and verify
    expect(that % true == chip.get_input_pin(7));
    expect(that % false == chip.get_input_pin(0));
    expect(throws<hal::argument_out_of_domain>(
      [&] { static_cast<void>(chip.get_input_pin(8)); }));
  };
}

void adc_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "get_adc_reading() selects the pin, then reads two bytes"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0xAB, 0xC0 };
    tla2528 chip(i2c);

    // Exercise
    auto const sample = chip.get_adc_reading(3);

    // Verify: 12-bit 0xABC, repeated into 16 bits
    expect(that % 0xABCA == sample);
    expect(wires(i2c) ==
           std::vector{ writes({ write_register, channel_sel, 3 }),
                        wire{ .written = {}, .read_size = 2 } });
  };

  "get_adc_reading() only selects a pin when it changes"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    static_cast<void>(chip.get_adc_reading(4));
    static_cast<void>(chip.get_adc_reading(4));
    static_cast<void>(chip.get_adc_reading(0));
    static_cast<void>(chip.get_adc_reading(0));

    // Verify: select 4, read, read, select 0, read, read
    expect(wires(i2c) ==
           std::vector{ writes({ write_register, channel_sel, 4 }),
                        wire{ .written = {}, .read_size = 2 },
                        wire{ .written = {}, .read_size = 2 },
                        writes({ write_register, channel_sel, 0 }),
                        wire{ .written = {}, .read_size = 2 },
                        wire{ .written = {}, .read_size = 2 } });
  };

  "get_adc_reading() covers 0 to 0xFFFF"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise and verify
    i2c.read_queue = { 0x00, 0x00 };
    expect(that % 0x0000 == chip.get_adc_reading(0));
    i2c.read_queue = { 0xFF, 0xF0 };
    expect(that % 0xFFFF == chip.get_adc_reading(0));
    i2c.read_queue = { 0x80, 0x00 };
    expect(that % 0x8008 == chip.get_adc_reading(0));
  };

  "get_adc_reading() throws above pin 7 and doesn't touch the bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise and verify
    expect(throws<hal::argument_out_of_domain>(
      [&] { static_cast<void>(chip.get_adc_reading(8)); }));
    expect(that % true == i2c.calls.empty());
  };

  "get_adc_reading() throws no_such_device when the chip is missing"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      i2c.missing_address = address;
      tla2528 chip(i2c);

      // Exercise and verify
      expect(throws<hal::no_such_device>(
        [&] { static_cast<void>(chip.get_adc_reading(1)); }));
    };
}
}  // namespace

int main()
{
  constructor_test();
  set_pin_mode_test();
  output_test();
  input_test();
  adc_test();
}
