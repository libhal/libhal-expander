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
using hal::expander::canusb;
using namespace mp_units::si::unit_symbols;

/// A callback that counts how often it is called
struct counting_callback : hal::can_bus_off_callback
{
  int calls = 0;

  void callback() noexcept override
  {
    calls++;
  }
};

hal::can_message message(hal::u32 p_id, hal::u8 p_first)
{
  return { .id = p_id, .length = 1, .payload = { p_first } };
}

void constructor_test()
{
  using namespace boost::ut;

  "canusb() closes the channel and sets 100 kHz by default"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 4> buffer{};

    // Exercise
    canusb driver(serial, buffer);

    // Verify
    expect(that % 2U == serial.writes.size());
    expect(that % std::string("C\r") == serial.writes[0]);
    expect(that % std::string("S3\r") == serial.writes[1]);
    expect(that % 100'000U == driver.baud_rate().numerical_value_in(Hz));
  };

  "canusb() sets the baud rate it is given"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 4> buffer{};

    // Exercise
    canusb driver(serial, buffer, 500 * kHz);

    // Verify
    expect(that % 2U == serial.writes.size());
    expect(that % std::string("S6\r") == serial.writes[1]);
    expect(that % 500'000U == driver.baud_rate().numerical_value_in(Hz));
  };

  "canusb() rejects a rate the device doesn't have and sends nothing"_test =
    []() {
      // Setup
      test::fake_serial serial;
      std::array<hal::can_message, 4> buffer{};

      // Exercise and verify
      expect(throws<hal::operation_not_supported>(
        [&] { canusb driver(serial, buffer, 300 * kHz); }));
      expect(that % true == serial.writes.empty());
    };

  "canusb() needs room for a message"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 0> empty{};

    // Exercise and verify
    expect(throws<hal::argument_out_of_domain>(
      [&] { canusb driver(serial, empty); }));
  };

  "canusb() ignores what the port had received before it"_test = []() {
    // Setup
    test::fake_serial serial;
    serial.receive("t1111AA\r");
    std::array<hal::can_message, 4> buffer{};
    canusb driver(serial, buffer);

    // Exercise
    serial.receive("t2221BB\r");

    // Verify
    expect(that % 1U == driver.receive_count());
    expect(that % 0x222U == driver.receive_buffer()[0].id);
  };
}

void bus_manager_test()
{
  using namespace boost::ut;

  "baud_rate() sends the S command for each rate"_test = []() {
    // Setup
    constexpr std::array<std::pair<hal::u32, std::string_view>, 9> rates{ {
      { 10'000, "S0\r" },
      { 20'000, "S1\r" },
      { 50'000, "S2\r" },
      { 100'000, "S3\r" },
      { 125'000, "S4\r" },
      { 250'000, "S5\r" },
      { 500'000, "S6\r" },
      { 800'000, "S7\r" },
      { 1'000'000, "S8\r" },
    } };

    for (auto const& [rate, command] : rates) {
      test::fake_serial serial;
      std::array<hal::can_message, 2> buffer{};
      canusb driver(serial, buffer);
      canusb::bus_manager manager(driver);
      serial.writes.clear();  // the constructor's commands

      // Exercise
      manager.baud_rate(rate);

      // Verify
      expect(that % 1U == serial.writes.size());
      expect(that % std::string(command) == serial.writes[0]);
      expect(that % rate == driver.baud_rate().numerical_value_in(Hz));
    }
  };

  "baud_rate() rejects a rate the device doesn't have and sends nothing"_test =
    []() {
      // Setup
      test::fake_serial serial;
      std::array<hal::can_message, 2> buffer{};
      canusb driver(serial, buffer);
      canusb::bus_manager manager(driver);
      serial.writes.clear();  // the constructor's commands

      // Exercise and verify
      for (hal::u32 const rate : { 0U, 1'000U, 300'000U, 1'000'001U }) {
        expect(throws<hal::operation_not_supported>(
          [&] { manager.baud_rate(rate); }))
          << rate;
      }
      expect(that % true == serial.writes.empty());
      expect(that % 100'000U == driver.baud_rate().numerical_value_in(Hz));
    };

  "bus_on() opens the channel once"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);
    canusb::bus_manager manager(driver);
    serial.writes.clear();  // the constructor's commands

    // Exercise
    manager.bus_on();
    manager.bus_on();

    // Verify
    expect(that % 1U == serial.writes.size());
    expect(that % std::string("O\r") == serial.writes[0]);
  };

  "baud_rate() can't change the rate of an open channel"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);
    canusb::bus_manager manager(driver);
    serial.writes.clear();  // the constructor's commands
    manager.baud_rate(500'000);
    manager.bus_on();

    // Exercise and verify
    expect(throws<hal::operation_not_permitted>(
      [&] { manager.baud_rate(250'000); }));
    expect(that % 2U == serial.writes.size());
    expect(that % 500'000U == driver.baud_rate().numerical_value_in(Hz));
  };

  "filter_mode() accepts every mode and sends nothing"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);
    canusb::bus_manager manager(driver);
    serial.writes.clear();  // the constructor's commands

    // Exercise
    manager.filter_mode(hal::can_message_acceptance::none);
    manager.filter_mode(hal::can_message_acceptance::filtered);
    manager.filter_mode(hal::can_message_acceptance::all);

    // Verify
    expect(that % true == serial.writes.empty());
  };

  "on_bus_off() takes one subscriber at a time"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);
    canusb::bus_manager manager(driver);
    counting_callback first;
    counting_callback second;

    // Exercise and verify
    {
      auto subscription = manager.on_bus_off(first);
      expect(throws<hal::subscription_busy>(
        [&] { auto other = manager.on_bus_off(second); }));
    }
    expect(nothrow([&] { auto again = manager.on_bus_off(second); }));
    expect(that % 0 == first.calls + second.calls);
  };
}

void send_test()
{
  using namespace boost::ut;

  "send() throws until the channel is open"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);
    canusb::bus_manager manager(driver);
    serial.writes.clear();  // the constructor's commands

    // Exercise and verify
    expect(throws<hal::operation_not_permitted>(
      [&] { driver.send(message(0x111, 1)); }));
    expect(that % true == serial.writes.empty());
  };

  "send() writes the message as a frame"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);
    canusb::bus_manager manager(driver);
    serial.writes.clear();  // the constructor's commands
    manager.bus_on();

    // Exercise
    driver.send({ .id = 0x111, .length = 3, .payload = { 0xAB, 0xCD, 0xEF } });
    driver.send({ .id = 0x12345678,
                  .extended = true,
                  .remote_request = true,
                  .length = 4 });

    // Verify: the open command, then the two frames
    expect(that % 3U == serial.writes.size());
    expect(that % std::string("t1113ABCDEF\r") == serial.writes[1]);
    expect(that % std::string("R123456784\r") == serial.writes[2]);
  };
}

void receive_test()
{
  using namespace boost::ut;

  "receive_count() counts the messages read from the port"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 8> buffer{};
    canusb driver(serial, buffer);

    // Exercise
    serial.receive("t1113ABCDEF\r");
    auto const first = driver.receive_count();
    serial.receive("T000001231FF\rr2002\r");
    auto const all = driver.receive_count();

    // Verify
    expect(that % 1U == first);
    expect(that % 3U == all);
    auto const received = driver.receive_buffer();
    expect(that % 0x111U == received[0].id);
    expect(that % 3U == received[0].length);
    expect(that % 0xEFU == received[0].payload[2]);
    expect(that % true == received[1].extended);
    expect(that % 0x123U == received[1].id);
    expect(that % true == received[2].remote_request);
    expect(that % 0x200U == received[2].id);
    expect(that % 2U == received[2].length);
  };

  "a frame can arrive in pieces"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 4> buffer{};
    canusb driver(serial, buffer);

    // Exercise and verify
    serial.receive("t11");
    expect(that % 0U == driver.receive_count());
    serial.receive("13AB");
    expect(that % 0U == driver.receive_count());
    serial.receive("CDEF\r");
    expect(that % 1U == driver.receive_count());
    expect(that % 0xCDU == driver.receive_buffer()[0].payload[1]);
  };

  "replies to commands and bad frames are not messages"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 4> buffer{};
    canusb driver(serial, buffer);

    // Exercise: an OK, a bell, a version, a bad frame, then a good one
    serial.receive("\r\a\rV1013\rt1G11AA\rt0001AA\r");

    // Verify
    expect(that % 1U == driver.receive_count());
    expect(that % 0xAAU == driver.receive_buffer()[0].payload[0]);
  };

  "a line too long to be a frame is dropped, and the next one read"_test =
    []() {
      // Setup
      test::fake_serial serial;
      std::array<hal::can_message, 4> buffer{};
      canusb driver(serial, buffer);

      // Exercise
      serial.receive(std::string(100, 'F') + "\rt0011AA\r");

      // Verify
      expect(that % 1U == driver.receive_count());
      expect(that % 0x001U == driver.receive_buffer()[0].id);
    };

  "the receive buffer wraps, the oldest message first to go"_test = []() {
    // Setup
    test::fake_serial serial;
    std::array<hal::can_message, 2> buffer{};
    canusb driver(serial, buffer);

    // Exercise
    serial.receive("t0011AA\rt0021BB\rt0031CC\r");
    auto const count = driver.receive_count();
    auto const received = driver.receive_buffer();

    // Verify: the third message is where the first was
    expect(that % 3U == count);
    expect(that % 2U == received.size());
    expect(that % 0x003U == received[0].id);
    expect(that % 0x002U == received[1].id);
    expect(that % 0x003U == received[2].id);
  };

  "bytes the port overwrote before they were read are lost, nothing else"_test =
    []() {
      // Setup: a port that holds 16 bytes, which is two frames of 8
      test::fake_serial serial(16);
      std::array<hal::can_message, 8> buffer{};
      canusb driver(serial, buffer);

      // Exercise: four frames arrive without a read, the first two are gone
      serial.receive("t0011AA\rt0021BB\rt0031CC\rt0041DD\r");

      // Verify
      expect(that % 2U == driver.receive_count());
      expect(that % 0x003U == driver.receive_buffer()[0].id);
      expect(that % 0x004U == driver.receive_buffer()[1].id);

      // And reading carries on
      serial.receive("t0051EE\r");
      expect(that % 3U == driver.receive_count());
      expect(that % 0x005U == driver.receive_buffer()[2].id);
    };

  "a lost start of a line isn't taken for a frame"_test = []() {
    // Setup: a port that holds 16 bytes
    test::fake_serial serial(16);
    std::array<hal::can_message, 8> buffer{};
    canusb driver(serial, buffer);

    // Exercise: 21 bytes arrive, so the first 5 are gone. What is left is the
    // end of the first frame, "AA\r", all of the second, and the start of the
    // third.
    serial.receive("t0011AA\rt0021BB\rt0031");

    // Verify: only the whole frame is a message
    expect(that % 1U == driver.receive_count());
    expect(that % 0x002U == driver.receive_buffer()[0].id);

    // And the third frame is read when it ends
    serial.receive("CC\r");
    expect(that % 2U == driver.receive_count());
    expect(that % 0x003U == driver.receive_buffer()[1].id);
  };
}
}  // namespace

int main()
{
  constructor_test();
  bus_manager_test();
  send_test();
  receive_test();
}
