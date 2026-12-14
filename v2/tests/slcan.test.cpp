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
using hal::expander::slcan::adapter;
using hal::expander::slcan::decode;
using hal::expander::slcan::encode;

/// A frame's characters as the text they spell
std::string text_of(hal::can_message const& p_message)
{
  auto const frame = encode(p_message);
  return { frame.span().begin(), frame.span().end() };
}

/// A string as the bytes the decoder takes
std::vector<hal::byte> line(std::string_view p_text)
{
  return { p_text.begin(), p_text.end() };
}

std::optional<hal::can_message> decoded(std::string_view p_text)
{
  auto const bytes = line(p_text);
  return decode(bytes);
}

void encode_test()
{
  using namespace boost::ut;

  "encode() writes a standard data frame"_test = []() {
    // Setup
    hal::can_message const message{ .id = 0x111,
                                    .length = 3,
                                    .payload = { 0xAA, 0xBB, 0xCC } };

    // Exercise and verify
    expect(that % std::string("t1113AABBCC\r") == text_of(message));
  };

  "encode() writes an extended data frame"_test = []() {
    // Setup
    hal::can_message const message{
      .id = 0x123, .extended = true, .length = 1, .payload = { 0xFF }
    };

    // Exercise and verify
    expect(that % std::string("T000001231FF\r") == text_of(message));
  };

  "encode() writes remote frames with a length and no data"_test = []() {
    // Setup
    hal::can_message const standard{ .id = 0x111,
                                     .remote_request = true,
                                     .length = 2,
                                     .payload = { 0x12, 0x34 } };
    hal::can_message const extended{
      .id = 0x123, .extended = true, .remote_request = true, .length = 3
    };

    // Exercise and verify
    expect(that % std::string("r1112\r") == text_of(standard));
    expect(that % std::string("R000001233\r") == text_of(extended));
  };

  "encode() writes upper case digits, and no data for length 0"_test = []() {
    // Setup
    hal::can_message const message{ .id = 0x7AB,
                                    .length = 0,
                                    .payload = { 0xEE } };

    // Exercise and verify
    expect(that % std::string("t7AB0\r") == text_of(message));
    expect(that % std::string("t0000\r") == text_of({}));
  };

  "encode() writes the longest frame in 28 characters"_test = []() {
    // Setup
    hal::can_message const message{
      .id = 0x1ABC'DEF0,
      .extended = true,
      .length = 8,
      .payload = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
    };

    // Exercise
    auto const frame = encode(message);

    // Verify
    expect(that % std::string("T1ABCDEF080123456789ABCDEF\r") ==
           text_of(message));
    expect(that % hal::expander::slcan::max_frame_size ==
           std::size_t{ frame.size + 1U });
  };

  "encode() cuts the ID to its kind's bits and the length to 8"_test = []() {
    // Setup
    hal::can_message const standard{ .id = 0xFFFF'F123 };
    hal::can_message const extended{ .id = 0xFFFF'FFFF, .extended = true };
    hal::can_message const long_message{
      .id = 1, .length = 200, .payload = { 1, 2, 3, 4, 5, 6, 7, 8 }
    };

    // Exercise and verify
    expect(that % std::string("t1230\r") == text_of(standard));
    expect(that % std::string("T1FFFFFFF0\r") == text_of(extended));
    expect(that % std::string("t001801020304050607"
                              "08\r") ==
           text_of(long_message));
  };
}

void decode_test()
{
  using namespace boost::ut;

  "decode() reads a standard data frame"_test = []() {
    // Exercise
    auto const message = decoded("t1113AABBCC");

    // Verify
    expect(that % true == message.has_value());
    expect(that % 0x111U == message->id);
    expect(that % false == message->extended);
    expect(that % false == message->remote_request);
    expect(that % 3U == message->length);
    expect(that % true ==
           (message->payload == std::array<hal::byte, 8>{ 0xAA, 0xBB, 0xCC }));
  };

  "decode() reads an extended data frame"_test = []() {
    // Exercise
    auto const message = decoded("T1ABCDEF020123");

    // Verify
    expect(that % true == message.has_value());
    expect(that % 0x1ABC'DEF0U == message->id);
    expect(that % true == message->extended);
    expect(that % 2U == message->length);
    expect(that % 0x01U == message->payload[0]);
    expect(that % 0x23U == message->payload[1]);
  };

  "decode() reads a remote frame with a length and no data"_test = []() {
    // Exercise
    auto const standard = decoded("r1112");
    auto const extended = decoded("R000001233");

    // Verify: libhal 4 only accepted these with a length of 0
    expect(that % true == standard.has_value());
    expect(that % true == standard->remote_request);
    expect(that % 2U == standard->length);
    expect(that % true == extended.has_value());
    expect(that % true == (extended->remote_request and extended->extended));
    expect(that % 3U == extended->length);
    expect(that % 0x123U == extended->id);
  };

  "decode() accepts lower case digits"_test = []() {
    // Exercise
    auto const message = decoded("t7ab2cdef");

    // Verify
    expect(that % true == message.has_value());
    expect(that % 0x7ABU == message->id);
    expect(that % 0xCDU == message->payload[0]);
    expect(that % 0xEFU == message->payload[1]);
  };

  "decode() reads what encode() wrote, for every length"_test = []() {
    for (bool const extended : { false, true }) {
      for (bool const remote : { false, true }) {
        for (hal::u8 length = 0; length <= 8; length++) {
          // Setup
          hal::can_message message{ .id = 0x155,
                                    .extended = extended,
                                    .remote_request = remote,
                                    .length = length,
                                    .payload = { 1, 2, 3, 4, 5, 6, 7, 8 } };
          if (remote) {
            message.payload = {};
          }
          auto const frame = encode(message);
          // The characters without their carriage return
          auto const characters = frame.span().first(frame.size - 1U);

          // Exercise
          auto const read = decode(characters);

          // Verify
          expect(that % true == read.has_value());
          expect(that % true == (read == message)) << "length" << length;
        }
      }
    }
  };

  "decode() ignores lines that aren't frames"_test = []() {
    // Exercise and verify
    for (std::string_view const text :
         { "", "\a", "z", "F00", "V1013", "t", "t11", "t111", "T0000012" }) {
      expect(that % false == decoded(text).has_value()) << text;
    }
  };

  "decode() rejects a bad ID, length or data"_test = []() {
    // Exercise and verify
    for (std::string_view const text : {
           "t1G13AABBCC",            // not a hex digit in the ID
           "t1113AABBCG",            // not a hex digit in the data
           "t111GAABBCC",            // not a hex digit in the length
           "t1119AABBCCDDEEFF00AA",  // length above 8
           "t111aAABBCC",            // length above 8, in lower case
           "t1113AABB",              // data too short
           "t1113AABBCCDD",          // data too long
           "t1113AABBC",             // an odd number of data digits
           "r11120",                 // a remote frame has no data
           "tFFF0",                  // 12-bit ID
           "T200000000",             // 30-bit ID
         }) {
      expect(that % false == decoded(text).has_value()) << text;
    }
  };
}
/// Everything written to the serial port, as one string
std::string written(test::fake_serial const& p_serial)
{
  std::string text;
  for (auto const& write : p_serial.writes) {
    text += write;
  }
  return text;
}

void adapter_test()
{
  using namespace boost::ut;

  "a lone carriage return succeeds"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("\r\r");
    auto const ran = device.poll();

    // Verify
    expect(that % true == ran);
    expect(that % std::string("\r\r") == written(serial));
  };

  "poll() returns false when no whole command has arrived"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("S6");
    auto const ran = device.poll();

    // Verify
    expect(that % false == ran);
    expect(that % std::string() == written(serial));
  };

  "V returns the version"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can, 0x1013);

    // Exercise
    serial.receive("V\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("V1013\r") == written(serial));
  };

  "S sets a standard baud rate"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("S0\rS6\rS8\rS9\rS\rS66\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\r\r\a\a\a") == written(serial));
    expect(std::vector<hal::u32>{ 10'000, 500'000, 1'000'000 } ==
           can.baud_rates);
  };

  "s sets the baud rate from SJA1000 bit timing"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise: 125 kHz, then 2.67 MHz (too fast), then a bad digit
    serial.receive("s031C\rs0000\rs03G1\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\a\a") == written(serial));
    expect(std::vector<hal::u32>{ 125'000 } == can.baud_rates);
  };

  "O opens the channel and calls bus_on()"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise: open, open again, close, close again
    serial.receive("O\rO\rC\rC\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\a\r\a") == written(serial));
    expect(that % 1 == can.bus_on_calls);
  };

  "settings can't change while the channel is open"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("O\rS6\rs031C\rM1\rm1\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\a\a\a\a") == written(serial));
    expect(can.baud_rates.empty());
  };

  "frames are sent only while the channel is open"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("t1231AA\rO\rt1231AA\rT000004561BB\rr1232\rt12G1AA\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\a\r\r\r\r\a") == written(serial));
    expect(that % 3U == can.sent.size());
    expect(that % 0x123U == can.sent[0].id);
    expect(that % 0xAAU == can.sent[0].payload[0]);
    expect(that % true == can.sent[1].extended);
    expect(that % 0x456U == can.sent[1].id);
    expect(that % true == can.sent[2].remote_request);
    expect(that % 2U == can.sent[2].length);
  };

  "a send that fails answers with a bell"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);
    serial.receive("O\r");
    (void)device.poll();

    // Exercise
    can.unacknowledged = true;
    serial.receive("t1231AA\r");
    (void)device.poll();
    can.unacknowledged = false;
    can.bus_off = true;
    serial.receive("t1231AA\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\a\a") == written(serial));
    expect(can.sent.empty());
  };

  "closing and opening the channel rejoins the bus after bus-off"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);
    serial.receive("O\r");
    (void)device.poll();

    // Exercise
    can.bus_off = true;
    serial.receive("t1231AA\rC\rO\rt1231AA\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\a\r\r\r") == written(serial));
    expect(that % 1U == can.sent.size());
  };

  "received messages are reported only while the channel is open"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise: one message before opening, one after
    can.receive({ .id = 0x111, .length = 1, .payload = { 0x11 } });
    serial.receive("O\r");
    (void)device.poll();
    can.receive({ .id = 0x123, .length = 1, .payload = { 0xAA } });
    (void)device.poll();
    serial.receive("C\r");
    (void)device.poll();
    can.receive({ .id = 0x222, .length = 1, .payload = { 0x22 } });
    (void)device.poll();

    // Verify
    expect(that % std::string("\rt1231AA\r\r") == written(serial));
  };

  "the acceptance code and mask filter received messages"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("M120\rm7F0\rO\r");
    (void)device.poll();
    can.receive({ .id = 0x123, .length = 0 });
    can.receive({ .id = 0x133, .length = 0 });
    can.receive({ .id = 0x0000'0125, .extended = true, .length = 0 });
    (void)device.poll();

    // Verify
    expect(that % std::string("\r\r\rt1230\rT000001250\r") == written(serial));
  };

  "messages overwritten before poll() are skipped"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can(2);
    adapter device(serial, can, can);
    serial.receive("O\r");
    (void)device.poll();

    // Exercise
    for (hal::u8 id = 1; id <= 3; id++) {
      can.receive({ .id = id, .length = 0 });
    }
    (void)device.poll();

    // Verify
    expect(that % std::string("\rt0020\rt0030\r") == written(serial));
  };

  "F returns the status flags"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can(2);
    adapter device(serial, can, can);

    // Exercise: closed, then open, then with the receive buffer full
    serial.receive("F\rO\rF\r");
    (void)device.poll();
    can.receive({ .id = 1 });
    can.receive({ .id = 2 });
    serial.receive("F\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\a\rF00\rF01\rt0010\rt0020\r") ==
           written(serial));
  };

  "a line too long is answered with a bell, and the next one runs"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive(std::string(100, 'F') + "\rO\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\a\r") == written(serial));
    expect(that % 1 == can.bus_on_calls);
  };

  "a command that lost bytes to an overrun is answered with a bell"_test =
    []() {
      // Setup
      test::fake_serial serial(8);
      test::fake_can can;
      adapter device(serial, can, can);

      // Exercise: the line holding "S6" loses its first bytes; "O" is whole
      serial.receive("XXXXXXXS6\rO\r");
      (void)device.poll();

      // Verify
      expect(that % std::string("\a\r") == written(serial));
      expect(can.baud_rates.empty());
      expect(that % 1 == can.bus_on_calls);
    };

  "unknown commands are answered with a bell"_test = []() {
    // Setup
    test::fake_serial serial;
    test::fake_can can;
    adapter device(serial, can, can);

    // Exercise
    serial.receive("N\rZ1\rx\r");
    (void)device.poll();

    // Verify
    expect(that % std::string("\a\a\a") == written(serial));
  };
}
}  // namespace

int main()
{
  encode_test();
  decode_test();
  adapter_test();
}
