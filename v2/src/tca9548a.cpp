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

module hal.expander;

import std;

import hal;
import hal.util;

import :tca9548a;

namespace hal::expander {
namespace {
constexpr hal::byte first_address = 0b111'0000;
constexpr hal::byte last_address = 0b111'0111;
}  // namespace

tca9548a::tca9548a(hal::ref<hal::i2c> p_i2c, hal::byte p_address)
  : m_i2c(p_i2c)
  , m_address(p_address)
{
  if ((p_address < first_address) or (p_address > last_address)) {
    throw hal::argument_out_of_domain(this);
  }
}

void tca9548a::set_ports(std::bitset<8> p_ports)
{
  std::array const control{ static_cast<hal::byte>(p_ports.to_ulong()) };
  hal::write(*m_i2c, m_address, { control });
}

std::bitset<8> tca9548a::get_ports_status()
{
  return { hal::read<1>(*m_i2c, m_address)[0] };
}
}  // namespace hal::expander
