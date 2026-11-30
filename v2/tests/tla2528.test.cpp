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

void claim_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "an adapter holds its pin until it is destroyed"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    {
      tla2528::adc sensor(chip, 2);

      // Exercise and verify: the pin is taken
      expect(throws<hal::device_or_resource_busy>(
        [&] { tla2528::adc again(chip, 2); }));
      expect(throws<hal::device_or_resource_busy>(
        [&] { tla2528::input_pin again(chip, 2); }));
      expect(throws<hal::device_or_resource_busy>(
        [&] { tla2528::output_pin again(chip, 2); }));
      expect(throws<hal::device_or_resource_busy>(
        [&] { chip.set_pin_mode(pin_mode::input_pin, 2); }));

      // Other pins are free
      expect(nothrow([&] { tla2528::input_pin other(chip, 3); }));
    }

    // Exercise and verify: it was released
    expect(nothrow([&] { tla2528::output_pin reuse(chip, 2); }));
    expect(nothrow([&] { chip.set_pin_mode(pin_mode::adc, 2); }));
  };

  "a rejected adapter touches nothing and holds nothing"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);
    tla2528::input_pin held(chip, 1);
    auto const calls = i2c.calls.size();

    // Exercise and verify
    expect(throws<hal::device_or_resource_busy>(
      [&] { tla2528::adc again(chip, 1); }));
    expect(throws<hal::argument_out_of_domain>(
      [&] { tla2528::adc past_the_end(chip, 8); }));
    expect(throws<hal::operation_not_supported>([&] {
      tla2528::output_pin pulled(
        chip, 4, { .resistor = hal::pin_resistor::pull_up });
    }));
    expect(that % calls == i2c.calls.size());
    expect(nothrow([&] { tla2528::adc free(chip, 4); }));
  };
}

void adc_adapter_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "adc makes the pin an analog input and reads it"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0xFF, 0xF0 };
    tla2528 chip(i2c);

    // Exercise
    tla2528::adc sensor(chip, 5);
    auto const sample = sensor.read();

    // Verify
    expect(that % 0xFFFF == sample);
    expect(wires(i2c) ==
           std::vector{ writes({ clear_bits, pin_cfg, 0x20 }),
                        writes({ write_register, channel_sel, 5 }),
                        wire{ .written = {}, .read_size = 2 } });
  };
}

void input_adapter_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "input_pin makes the pin a digital input and reads its level"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0000'0100 };
    tla2528 chip(i2c);

    // Exercise
    tla2528::input_pin pin(chip, 2);
    auto const level = pin.level();

    // Verify
    expect(that % true == level);
    expect(wires(i2c) ==
           std::vector{
             writes({ set_bits, pin_cfg, 0b100 }),
             writes({ clear_bits, gpio_cfg, 0b100 }),
             wire{ .written = { read_register, gpi_value }, .read_size = 1 } });
  };

  "input_pin only accepts no resistor"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);
    tla2528::input_pin pin(chip, 0);

    // Exercise and verify
    expect(
      nothrow([&] { pin.configure({ .resistor = hal::pin_resistor::none }); }));
    expect(throws<hal::operation_not_supported>(
      [&] { pin.configure({ .resistor = hal::pin_resistor::pull_up }); }));
    expect(throws<hal::operation_not_supported>(
      [&] { pin.configure({ .resistor = hal::pin_resistor::pull_down }); }));
    // The default settings of hal::pin_settings pull up, which the chip can't
    // do
    expect(throws<hal::operation_not_supported>(
      [&] { tla2528::input_pin other(chip, 1, hal::pin_settings{}); }));
  };
}

void output_adapter_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "output_pin makes the pin push-pull without reading its level"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    tla2528::output_pin pin(chip, 6);

    // Verify
    expect(wires(i2c) == std::vector{ writes({ set_bits, gpo_drive_cfg, 0x40 }),
                                      writes({ set_bits, pin_cfg, 0x40 }),
                                      writes({ set_bits, gpio_cfg, 0x40 }) });
  };

  "output_pin with open_drain clears the drive bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);

    // Exercise
    tla2528::output_pin pin(
      chip, 6, { .resistor = hal::pin_resistor::none, .open_drain = true });

    // Verify
    expect(wires(i2c)[0] == writes({ clear_bits, gpo_drive_cfg, 0x40 }));
  };

  "output_pin starts at the level its output register has"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0100'0000, 0b0100'0000, 0b0100'0000, 0x00 };
    tla2528 chip(i2c);
    tla2528 other(i2c);

    // Exercise
    tla2528::output_pin high(chip, 6);
    auto const calls = i2c.calls.size();
    auto const level = high.level();

    // Verify: the level is read from the chip, without changing its output
    expect(that % true == level);
    expect(that % (calls + 2) == i2c.calls.size());
    tla2528::output_pin low(other, 6);
    expect(that % false == low.level());
  };

  "output_pin's level() reads the push-pull output register each time"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      tla2528 chip(i2c);
      tla2528::output_pin pin(chip, 1);
      auto const calls = i2c.calls.size();

      // Exercise
      i2c.read_queue = { 0b10, 0b10, 0b10, 0b00 };
      pin.level(true);
      auto const high = pin.level();
      pin.level(false);
      auto const low = pin.level();

      // Verify: two writes and two reads per level query
      expect(that % true == high);
      expect(that % false == low);
      expect(that % (calls + 6) == i2c.calls.size());
      expect(wires(i2c)[calls] == writes({ set_bits, gpo_value, 0b10 }));
      expect(wires(i2c)[calls + 3] == writes({ clear_bits, gpo_value, 0b10 }));
    };

  "output_pin's level() reads an open-drain pin's real level"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c);
    tla2528::output_pin pin(
      chip, 1, { .resistor = hal::pin_resistor::none, .open_drain = true });
    pin.level(true);
    i2c.read_queue = { 0b00 };

    // Exercise: released high, but something holds the line low
    auto const level = pin.level();

    // Verify
    expect(that % false == level);
    expect(wires(i2c).back() ==
           wire{ .written = { read_register, gpi_value }, .read_size = 1 });
  };

  "output_pin's configure() switches between push-pull and open-drain"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      tla2528 chip(i2c);
      tla2528::output_pin pin(chip, 0);
      auto const calls = i2c.calls.size();

      // Exercise
      pin.configure(
        { .resistor = hal::pin_resistor::none, .open_drain = true });

      // Verify
      expect(wires(i2c)[calls] == writes({ clear_bits, gpo_drive_cfg, 1 }));
      expect(throws<hal::operation_not_supported>(
        [&] { pin.configure({ .resistor = hal::pin_resistor::pull_down }); }));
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
  claim_test();
  adc_adapter_test();
  input_adapter_test();
  output_adapter_test();
}
