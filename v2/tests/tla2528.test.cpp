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
import hal.util;
import hal.expander;
import test_expander;

namespace {
// The bus helpers accept the driver, and use its limits
static_assert(hal::i2c_bus_rate<hal::expander::tla2528>(2'000'000 *
                                                        mp_units::si::hertz) ==
              1'000'000 * mp_units::si::hertz);
static_assert(hal::i2c_bus_slack<hal::expander::tla2528>() ==
              std::chrono::nanoseconds(1'001'400));

using bytes = std::vector<hal::byte>;
using pin_mode = hal::expander::tla2528::pin_mode;

constexpr hal::byte address = hal::expander::tla2528::default_address;

/// Every test that doesn't check the lock runs in one context
hal::no_op_lock lock;

/**
 * @brief Lock that records each lock and unlock, with how many transactions
 * the bus had seen at that moment
 */
class recording_lock : public hal::basic_lock
{
public:
  explicit recording_lock(test::fake_i2c const& p_i2c)
    : m_i2c(&p_i2c)
  {
  }

  ~recording_lock() = default;

  /// "lock@N" or "unlock@N", where N is the bus's transaction count
  std::vector<std::string> events;

private:
  void driver_lock() override
  {
    events.push_back(std::format("lock@{}", m_i2c->calls.size()));
  }

  void driver_unlock() override
  {
    events.push_back(std::format("unlock@{}", m_i2c->calls.size()));
  }

  test::fake_i2c const* m_i2c;
};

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
    hal::expander::tla2528 tla2528(i2c, lock);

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
    tla2528 chip(i2c, lock);

    // Exercise
    chip.set_pin_mode(pin_mode::adc, 2);

    // Verify
    expect(wires(i2c) == std::vector{ writes({ clear_bits, pin_cfg, 0b100 }) });
  };

  "set_pin_mode(input_pin) makes the pin a GPIO input"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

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
      tla2528 chip(i2c, lock);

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
    tla2528 chip(i2c, lock);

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
    tla2528 chip(i2c, lock);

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

  "output_level() changes one pin with the set and clear bit commands"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      tla2528 chip(i2c, lock);

      // Exercise
      chip.output_level(0, true);
      chip.output_level(5, true);
      chip.output_level(0, false);

      // Verify: nothing is read, and no pin's level is written but the one
      expect(wires(i2c) ==
             std::vector{ writes({ set_bits, gpo_value, 0x01 }),
                          writes({ set_bits, gpo_value, 0x20 }),
                          writes({ clear_bits, gpo_value, 0x01 }) });
    };

  "output_levels() writes every level in one register write"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

    // Exercise
    chip.output_levels(0b1010'0000);

    // Verify
    expect(wires(i2c) ==
           std::vector{ writes({ write_register, gpo_value, 0b1010'0000 }) });
  };

  "output_level() throws above pin 7 and doesn't touch the bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

    // Exercise and verify
    expect(
      throws<hal::argument_out_of_domain>([&] { chip.output_level(8, true); }));
    expect(that % true == i2c.calls.empty());
  };

  "output_levels() reads GPO_VALUE with a two byte command"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0100'0001 };
    tla2528 chip(i2c, lock);

    // Exercise
    auto const levels = chip.output_levels();

    // Verify
    expect(that % 0b0100'0001 == levels);
    expect(wires(i2c) ==
           std::vector{
             wire{ .written = { read_register, gpo_value }, .read_size = 1 } });
  };

  "output_level() picks one bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0100'0001, 0b0100'0001, 0b0100'0001 };
    tla2528 chip(i2c, lock);

    // Exercise and verify
    expect(that % true == chip.output_level(0));
    expect(that % false == chip.output_level(1));
    expect(that % true == chip.output_level(6));
  };
}

void input_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "input_levels() reads GPI_VALUE with a two byte command"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0xA5 };
    tla2528 chip(i2c, lock);

    // Exercise
    auto const levels = chip.input_levels();

    // Verify
    expect(that % 0xA5 == levels);
    expect(wires(i2c) ==
           std::vector{
             wire{ .written = { read_register, gpi_value }, .read_size = 1 } });
  };

  "input_level() picks one bit"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0x80, 0x80 };
    tla2528 chip(i2c, lock);

    // Exercise and verify
    expect(that % true == chip.input_level(7));
    expect(that % false == chip.input_level(0));
    expect(throws<hal::argument_out_of_domain>(
      [&] { static_cast<void>(chip.input_level(8)); }));
  };
}

void adc_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "adc_reading() selects the pin, then reads two bytes"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0xAB, 0xC0 };
    tla2528 chip(i2c, lock);

    // Exercise
    auto const sample = chip.adc_reading(3);

    // Verify: 12-bit 0xABC, repeated into 16 bits
    expect(that % 0xABCA == sample.value());
    expect(wires(i2c) ==
           std::vector{ writes({ write_register, channel_sel, 3 }),
                        wire{ .written = {}, .read_size = 2 } });
  };

  "adc_reading() selects the pin before every sample"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

    // Exercise
    static_cast<void>(chip.adc_reading(4));
    static_cast<void>(chip.adc_reading(4));
    static_cast<void>(chip.adc_reading(0));

    // Verify
    expect(wires(i2c) ==
           std::vector{ writes({ write_register, channel_sel, 4 }),
                        wire{ .written = {}, .read_size = 2 },
                        writes({ write_register, channel_sel, 4 }),
                        wire{ .written = {}, .read_size = 2 },
                        writes({ write_register, channel_sel, 0 }),
                        wire{ .written = {}, .read_size = 2 } });
  };

  "adc_reading() covers 0 to 0xFFFF"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

    // Exercise and verify
    i2c.read_queue = { 0x00, 0x00 };
    expect(that % 0x0000 == chip.adc_reading(0).value());
    i2c.read_queue = { 0xFF, 0xF0 };
    expect(that % 0xFFFF == chip.adc_reading(0).value());
    i2c.read_queue = { 0x80, 0x00 };
    expect(that % 0x8008 == chip.adc_reading(0).value());
  };

  "adc_reading() throws above pin 7 and doesn't touch the bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

    // Exercise and verify
    expect(throws<hal::argument_out_of_domain>(
      [&] { static_cast<void>(chip.adc_reading(8)); }));
    expect(that % true == i2c.calls.empty());
  };

  "adc_reading() throws no_such_device when the chip is missing"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.missing_address = address;
    tla2528 chip(i2c, lock);

    // Exercise and verify
    expect(throws<hal::no_such_device>(
      [&] { static_cast<void>(chip.adc_reading(1)); }));
  };
}

void claim_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "an adapter holds its pin until it is destroyed"_test = []() {
    // Setup
    test::fake_i2c i2c;
    tla2528 chip(i2c, lock);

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
    tla2528 chip(i2c, lock);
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
    tla2528 chip(i2c, lock);

    // Exercise
    tla2528::adc sensor(chip, 5);
    auto const sample = sensor.read();

    // Verify
    expect(that % 0xFFFF == sample.value());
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
    tla2528 chip(i2c, lock);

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
    tla2528 chip(i2c, lock);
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
    tla2528 chip(i2c, lock);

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
    tla2528 chip(i2c, lock);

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
    tla2528 chip(i2c, lock);
    tla2528 other(i2c, lock);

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
      tla2528 chip(i2c, lock);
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
    tla2528 chip(i2c, lock);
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
      tla2528 chip(i2c, lock);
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
void lock_test()
{
  using namespace boost::ut;
  using hal::expander::tla2528;

  "adc_reading() holds the lock across the selection and the sample"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      recording_lock chip_lock(i2c);
      tla2528 chip(i2c, chip_lock);

      // Exercise
      static_cast<void>(chip.adc_reading(2));

      // Verify
      expect(that % std::vector<std::string>{ "lock@0", "unlock@2" } ==
             chip_lock.events);
    };

  "adc_reading() releases the lock when the sample throws"_test = []() {
    // Setup
    test::fake_i2c i2c;
    recording_lock chip_lock(i2c);
    tla2528 chip(i2c, chip_lock);
    i2c.missing_address = address;

    // Exercise
    expect(throws<hal::no_such_device>(
      [&] { static_cast<void>(chip.adc_reading(2)); }));

    // Verify: the selection failed, so nothing was read
    expect(that % std::vector<std::string>{ "lock@0", "unlock@1" } ==
           chip_lock.events);
  };

  "set_pin_mode() holds the lock"_test = []() {
    // Setup
    test::fake_i2c i2c;
    recording_lock chip_lock(i2c);
    tla2528 chip(i2c, chip_lock);

    // Exercise
    chip.set_pin_mode(pin_mode::adc, 1);

    // Verify
    expect(that % std::vector<std::string>{ "lock@0", "unlock@1" } ==
           chip_lock.events);
  };

  "an adapter holds the lock while it takes and gives back its pin"_test =
    []() {
      // Setup
      test::fake_i2c i2c;
      recording_lock chip_lock(i2c);
      tla2528 chip(i2c, chip_lock);

      // Exercise
      {
        tla2528::adc sensor(chip, 1);
      }

      // Verify: taking the pin configures it, giving it back doesn't
      expect(that %
               std::vector<std::string>{
                 "lock@0", "unlock@1", "lock@1", "unlock@1" } ==
             chip_lock.events);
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
  lock_test();
}
