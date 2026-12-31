#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>

namespace nam::sha256
{
inline constexpr std::uintmax_t kDefaultMaxHashFileBytes = 64U * 1024U * 1024U;

inline std::uint32_t RotateRight(const std::uint32_t value, const std::uint32_t amount)
{
  return (value >> amount) | (value << (32U - amount));
}

class Sha256
{
public:
  void Update(const std::uint8_t* bytes, const std::size_t size)
  {
    for (std::size_t index = 0; index < size; ++index)
    {
      mData[mDataLength++] = bytes[index];
      if (mDataLength == mData.size())
      {
        Transform();
        mBitLength += 512U;
        mDataLength = 0U;
      }
    }
  }

  std::array<std::uint8_t, 32> Finalize()
  {
    std::size_t index = mDataLength;
    mData[index++] = 0x80U;
    if (index > 56U)
    {
      std::fill(mData.begin() + static_cast<std::ptrdiff_t>(index), mData.end(), 0U);
      Transform();
      index = 0U;
    }
    std::fill(mData.begin() + static_cast<std::ptrdiff_t>(index), mData.begin() + 56, 0U);

    mBitLength += static_cast<std::uint64_t>(mDataLength) * 8U;
    for (std::size_t byte = 0; byte < 8U; ++byte)
      mData[63U - byte] = static_cast<std::uint8_t>(mBitLength >> (byte * 8U));
    Transform();

    std::array<std::uint8_t, 32> digest{};
    for (std::size_t word = 0; word < mState.size(); ++word)
      for (std::size_t byte = 0; byte < 4U; ++byte)
        digest[word * 4U + byte] = static_cast<std::uint8_t>(mState[word] >> (24U - byte * 8U));
    return digest;
  }

private:
  void Transform()
  {
    static constexpr std::array<std::uint32_t, 64> constants{
      0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
      0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
      0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
      0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
      0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
      0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
      0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
      0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
    };

    std::array<std::uint32_t, 64> words{};
    for (std::size_t index = 0; index < 16U; ++index)
    {
      const std::size_t offset = index * 4U;
      words[index] =
        (static_cast<std::uint32_t>(mData[offset]) << 24U) | (static_cast<std::uint32_t>(mData[offset + 1U]) << 16U)
        | (static_cast<std::uint32_t>(mData[offset + 2U]) << 8U) | static_cast<std::uint32_t>(mData[offset + 3U]);
    }
    for (std::size_t index = 16U; index < words.size(); ++index)
    {
      const std::uint32_t s0 =
        RotateRight(words[index - 15U], 7U) ^ RotateRight(words[index - 15U], 18U) ^ (words[index - 15U] >> 3U);
      const std::uint32_t s1 =
        RotateRight(words[index - 2U], 17U) ^ RotateRight(words[index - 2U], 19U) ^ (words[index - 2U] >> 10U);
      words[index] = words[index - 16U] + s0 + words[index - 7U] + s1;
    }

    std::uint32_t a = mState[0];
    std::uint32_t b = mState[1];
    std::uint32_t c = mState[2];
    std::uint32_t d = mState[3];
    std::uint32_t e = mState[4];
    std::uint32_t f = mState[5];
    std::uint32_t g = mState[6];
    std::uint32_t h = mState[7];

    for (std::size_t index = 0; index < words.size(); ++index)
    {
      const std::uint32_t sum1 = RotateRight(e, 6U) ^ RotateRight(e, 11U) ^ RotateRight(e, 25U);
      const std::uint32_t choice = (e & f) ^ (~e & g);
      const std::uint32_t temp1 = h + sum1 + choice + constants[index] + words[index];
      const std::uint32_t sum0 = RotateRight(a, 2U) ^ RotateRight(a, 13U) ^ RotateRight(a, 22U);
      const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t temp2 = sum0 + majority;

      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }

    mState[0] += a;
    mState[1] += b;
    mState[2] += c;
    mState[3] += d;
    mState[4] += e;
    mState[5] += f;
    mState[6] += g;
    mState[7] += h;
  }

  std::array<std::uint8_t, 64> mData{};
  std::size_t mDataLength = 0U;
  std::uint64_t mBitLength = 0U;
  std::array<std::uint32_t, 8> mState{
    0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU, 0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
  };
};

inline std::array<std::uint8_t, 32> Sha256Bytes(const std::uint8_t* bytes, const std::size_t size)
{
  Sha256 hash;
  hash.Update(bytes, size);
  return hash.Finalize();
}

inline std::string DigestHex(const std::array<std::uint8_t, 32>& digest)
{
  std::ostringstream result;
  result << std::hex << std::setfill('0');
  for (const auto byte : digest)
    result << std::setw(2) << static_cast<unsigned int>(byte);
  return result.str();
}

inline bool IsLowerHexSha256(const std::string& value)
{
  return value.size() == 64U && std::all_of(value.begin(), value.end(), [](const char character) {
           return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
         });
}

inline std::string Sha256File(const std::filesystem::path& path,
                              const std::uintmax_t max_bytes = kDefaultMaxHashFileBytes)
{
  if (!std::filesystem::is_regular_file(path))
    throw std::invalid_argument("SHA-256 verification path is not a regular file");
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open())
    throw std::runtime_error("Unable to open file for SHA-256 verification");
  Sha256 hash;
  std::array<char, 16384> buffer{};
  std::uintmax_t total_read = 0U;
  while (file)
  {
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto count = file.gcount();
    if (count > 0)
    {
      const auto chunk = static_cast<std::uintmax_t>(count);
      if (chunk > max_bytes || total_read > max_bytes - chunk)
        throw std::invalid_argument("File exceeds the SHA-256 verification size limit");
      total_read += chunk;
      hash.Update(reinterpret_cast<const std::uint8_t*>(buffer.data()), static_cast<std::size_t>(count));
    }
  }
  if (!file.eof())
    throw std::runtime_error("Unable to finish SHA-256 verification");

  return DigestHex(hash.Finalize());
}
} // namespace nam::sha256
