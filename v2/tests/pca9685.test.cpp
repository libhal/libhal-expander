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
static_assert(hal::i2c_bus_rate<hal::expander::pca9685>(2'000'000 *
                                                        mp_units::si::hertz) ==
              1'000'000 * mp_units::si::hertz);
static_assert(hal::i2c_bus_slack<hal::expander::pca9685>() ==
              std::chrono::nanoseconds(1'000'000));

using bytes = std::vector<hal::byte>;
using namespace std::chrono_literals;
using namespace mp_units::si::unit_symbols;

constexpr hal::byte address = hal::expander::pca9685::default_address;

/// The transactions after the constructor's
std::vector<test::i2c_call> after(test::fake_i2c const& p_i2c,
                                  std::size_t p_skip)
{
  return { p_i2c.calls.begin() + static_cast<std::ptrdiff_t>(p_skip),
           p_i2c.calls.end() };
}

/// Two calls compare equal by what they put on the wire
bool wrote(test::i2c_call const& p_call, bytes const& p_bytes)
{
  return (p_call.address == address) and (p_call.written == p_bytes) and
         (p_call.read_size == 0);
}

void constructor_test()
{
  using namespace boost::ut;
  using hal::expander::pca9685;

  "pca9685() writes MODE2 and MODE1"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    // Exercise
    pca9685 pwm(i2c);

    // Verify
    expect(that % 3U == i2c.calls.size());
    // MODE2: totem pole outputs, nothing else
    expect(wrote(i2c.calls[0], { 0x01, 0b0000'0100 }));
    // MODE1: auto increment, awake
    expect(wrote(i2c.calls[1], { 0x00, 0b0010'0000 }));
    // After the oscillator starts: RESTART
    expect(wrote(i2c.calls[2], { 0x00, 0b1010'0000 }));
  };

  "pca9685() waits for the oscillator"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    // Exercise
    pca9685 pwm(i2c);

    // Verify
    expect(that % 1U == test::installed_waiter.sleeps.size());
    expect(that % true == (test::installed_waiter.sleeps[0] == 500us));
  };

  "pca9685() with sleep set leaves the chip asleep and doesn't wait"_test =
    []() {
      // Setup
      test::waiter_guard waiter;
      test::fake_i2c i2c;

      // Exercise
      pca9685 pwm(i2c, address, { .sleep = true });

      // Verify
      expect(that % 2U == i2c.calls.size());
      expect(wrote(i2c.calls[1], { 0x00, 0b0011'0000 }));
      expect(that % true == test::installed_waiter.sleeps.empty());
    };

  "pca9685() encodes every setting into MODE2"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    // Exercise
    pca9685 pwm(
      i2c,
      address,
      { .invert_outputs = true,
        .output_changes_on_i2c_acknowledge = true,
        .totem_pole_output = false,
        .pin_disabled_state = pca9685::disabled_pin_state::set_high });

    // Verify: INVRT, OCH, no OUTDRV, OUTNE = 01
    expect(wrote(i2c.calls[0], { 0x01, 0b0001'1001 }));
  };

  "pca9685() encodes the disabled pin states"_test = []() {
    // Setup
    test::waiter_guard waiter;
    constexpr std::array<std::pair<pca9685::disabled_pin_state, hal::byte>, 3>
      expected{ { { pca9685::disabled_pin_state::set_low, 0b00 },
                  { pca9685::disabled_pin_state::set_high, 0b01 },
                  { pca9685::disabled_pin_state::set_high_z, 0b10 } } };

    for (auto const& [state, bits] : expected) {
      test::fake_i2c i2c;

      // Exercise
      pca9685 pwm(i2c, address, { .pin_disabled_state = state });

      // Verify: OUTDRV stays set
      expect(wrote(i2c.calls[0],
                   { 0x01, static_cast<hal::byte>(0b0000'0100U | bits) }));
    }
  };

  "pca9685() accepts 0x40 through 0x7F and rejects the rest"_test = []() {
    // Setup
    test::waiter_guard waiter;

    // Exercise and verify
    for (hal::byte test_address : { 0x40, 0x41, 0x70, 0x7F }) {
      test::fake_i2c i2c;

      expect(nothrow([&] { pca9685 pwm(i2c, test_address); }));
      expect(that % test_address == i2c.calls[0].address);
    }
    for (hal::byte test_address : { 0x00, 0x08, 0x3F }) {
      test::fake_i2c i2c;
      expect(throws<hal::argument_out_of_domain>(
        [&] { pca9685 pwm(i2c, test_address); }));
      expect(that % true == i2c.calls.empty());
    }
  };

  "pca9685() throws no_such_device when the chip is missing"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;
    i2c.missing_address = address;

    // Exercise and verify
    expect(throws<hal::no_such_device>([&] { pca9685 pwm(i2c); }));
  };
}

void frequency_test()
{
  using namespace boost::ut;
  using hal::expander::pca9685;

  "frequency() reads what the chip was last set to"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);

    // Exercise
    i2c.read_queue = { 0x1E };
    auto const frequency = pwm.frequency();

    // Verify: 25 MHz / (4096 * 31), which the datasheet calls 200 Hz
    expect(that % 197U == frequency.numerical_value_in(Hz));
    expect(that % 4U == i2c.calls.size());
  };

  "frequency(50 Hz) sleeps the chip, writes PRE_SCALE, then wakes it"_test =
    []() {
      // Setup
      test::waiter_guard waiter;
      test::fake_i2c i2c;

      pca9685 pwm(i2c);
      auto const before = i2c.calls.size();
      test::installed_waiter.sleeps.clear();

      // Exercise
      pwm.frequency(50 * Hz);

      // Verify: round(25 MHz / (4096 * 50)) - 1 = 121
      auto const calls = after(i2c, before);
      expect(that % 5U == calls.size());
      expect(that % bytes{ 0x00 } == calls[0].written);
      expect(wrote(calls[1], { 0x00, 0b0011'0000 }));
      expect(wrote(calls[2], { 0xFE, 121 }));
      expect(wrote(calls[3], { 0x00, 0b0010'0000 }));
      expect(wrote(calls[4], { 0x00, 0b1010'0000 }));
      expect(that % 1U == test::installed_waiter.sleeps.size());
      i2c.read_queue = { 121 };
      expect(that % 50U == pwm.frequency().numerical_value_in(Hz));
    };

  "frequency() leaves a chip that was asleep asleep"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c, address, { .sleep = true });
    auto const before = i2c.calls.size();

    // Exercise
    i2c.read_queue = { 0x10 };
    pwm.frequency(1000 * Hz);

    // Verify: round(25 MHz / (4096 * 1000)) - 1 = 5
    auto const calls = after(i2c, before);
    expect(that % 4U == calls.size());
    expect(wrote(calls[2], { 0xFE, 5 }));
    expect(wrote(calls[3], { 0x00, 0b0011'0000 }));
    expect(that % true == test::installed_waiter.sleeps.empty());
  };

  "frequency() makes the nearest frequency the chip can"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);

    // Exercise and verify: below 24 Hz and above 1526 Hz are clamped
    // 24 Hz is PRE_SCALE 253; the chip's own limit is 255, which is 23.8 Hz
    pwm.frequency(1 * Hz);
    expect(that % 253 == i2c.calls[i2c.calls.size() - 3].written[1]);
    i2c.read_queue = { 253 };
    expect(that % 24U == pwm.frequency().numerical_value_in(Hz));

    pwm.frequency(0 * Hz);
    expect(that % 253 == i2c.calls[i2c.calls.size() - 3].written[1]);

    pwm.frequency(100'000 * Hz);
    expect(that % 3 == i2c.calls[i2c.calls.size() - 3].written[1]);
    i2c.read_queue = { 3 };
    expect(that % 1526U == pwm.frequency().numerical_value_in(Hz));

    pwm.frequency(4'000'000'000U * Hz);
    expect(that % 3 == i2c.calls[i2c.calls.size() - 3].written[1]);
  };
}

void duty_cycle_test()
{
  using namespace boost::ut;
  using hal::expander::pca9685;

  "channels() has 16 channels"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);

    // Exercise and verify
    expect(that % 16U == pwm.channels().size());
  };

  "duty_cycle() writes one channel's four registers"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);
    auto const before = i2c.calls.size();

    // Exercise: 50% is 2048 of 4096 steps, which is 0x800
    pwm.channels()[3].duty_cycle(0.5f);

    // Verify: LED3_ON_L is 0x06 + (3 * 4)
    auto const calls = after(i2c, before);
    expect(that % 1U == calls.size());
    expect(wrote(calls[0], { 0x12, 0x00, 0x00, 0x00, 0x08 }));
  };

  "duty_cycle(0%) holds the output low"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);

    // Exercise
    pwm.channels()[0].duty_cycle(hal::upercent16{});

    // Verify: full off
    expect(wrote(i2c.calls.back(), { 0x06, 0x00, 0x00, 0x00, 0x10 }));
  };

  "duty_cycle(100%) holds the output high"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);

    // Exercise
    pwm.channels()[15].duty_cycle(1.0f);

    // Verify: full on, LED15_ON_L is 0x06 + (15 * 4)
    expect(wrote(i2c.calls.back(), { 0x42, 0x00, 0x10, 0x00, 0x00 }));
  };

  "duty_cycle() uses the upper 12 bits and reserves full on for 100%"_test =
    []() {
      // Setup
      test::waiter_guard waiter;
      test::fake_i2c i2c;

      pca9685 pwm(i2c);
      auto const channel = pwm.channels()[1];
      using hal::upercent16;

      struct step
      {
        hal::u16 duty;
        std::array<hal::byte, 4> registers;
      };
      constexpr hal::u16 max = hal::upercent16::full;
      std::array<step, 5> const steps{ {
        // A nonzero value below one count stays a zero-count pulse
        { .duty = 1, .registers = { 0x00, 0x00, 0x00, 0x00 } },
        // 1.0002 steps
        { .duty = 16, .registers = { 0x00, 0x00, 0x01, 0x00 } },
        // 2047.97 steps
        { .duty = max / 2, .registers = { 0x00, 0x00, 0xFF, 0x07 } },
        // 4094.9 steps
        { .duty = max - 16, .registers = { 0x00, 0x00, 0xFE, 0x0F } },
        // Below full scale must remain a pulse
        { .duty = max - 1, .registers = { 0x00, 0x00, 0xFF, 0x0F } },
      } };

      for (auto const& step : steps) {
        // Exercise
        channel.duty_cycle(upercent16{ step.duty });

        // Verify
        expect(wrote(i2c.calls.back(),
                     { 0x0A,
                       step.registers[0],
                       step.registers[1],
                       step.registers[2],
                       step.registers[3] }))
          << "duty" << step.duty;
      }
    };

  "duty_cycles() sets consecutive channels in one transaction"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);
    auto const before = i2c.calls.size();
    std::array<hal::upercent16, 3> const duty_cycles{ 0.0f, 0.25f, 1.0f };

    // Exercise
    pwm.channels().subspan(4, 3).duty_cycles(duty_cycles);

    // Verify: LED4_ON_L is 0x06 + (4 * 4) = 0x16, then 12 bytes
    auto const calls = after(i2c, before);
    expect(that % 1U == calls.size());
    expect(wrote(calls[0],
                 { 0x16,
                   0x00,
                   0x00,
                   0x00,
                   0x10,  // channel 4: off
                   0x00,
                   0x00,
                   0x00,
                   0x04,  // channel 5: 1024
                   0x00,
                   0x10,
                   0x00,
                   0x00 }));  // channel 6: on
  };

  "duty_cycles() on every channel is one 65 byte transaction"_test = []() {
    // Setup
    test::waiter_guard waiter;
    test::fake_i2c i2c;

    pca9685 pwm(i2c);
    auto const before = i2c.calls.size();
    std::array<hal::upercent16, 16> duty_cycles{};
    duty_cycles.fill(hal::upercent16{ 0.5f });

    // Exercise
    pwm.channels().duty_cycles(duty_cycles);

    // Verify
    auto const calls = after(i2c, before);
    expect(that % 1U == calls.size());
    expect(that % 65U == calls[0].written.size());
    expect(that % 0x06 == calls[0].written[0]);
  };
}
}  // namespace

int main()
{
  constructor_test();
  frequency_test();
  duty_cycle_test();
}
