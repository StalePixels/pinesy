// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  signature.cpp - an update's EdDSA signature
//
//  CI signs every update with Ed25519, as Sparkle's
//  sign_update does: the signature of the whole file, in
//  base64. Monocypher (../third_party/monocypher) does the
//  hashing and the check. The file is read in pieces, so a
//  large setup program is never all in memory.
//
//============================================================

#include "pinesy_core.hpp"

#include "monocypher.h"
#include "monocypher-ed25519.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

namespace pinesy::core::updates {

namespace {

// Standard base64, with or without padding; white space is skipped.
// Empty when the text is not base64.
std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view text)
{
	auto value = [](char c) -> int {
		if (c >= 'A' && c <= 'Z') return c - 'A';
		if (c >= 'a' && c <= 'z') return c - 'a' + 26;
		if (c >= '0' && c <= '9') return c - '0' + 52;
		if (c == '+') return 62;
		if (c == '/') return 63;
		return -1;
	};
	std::vector<std::uint8_t> out;
	std::uint32_t bits = 0;
	int count = 0;
	bool padding = false;
	for (char c : text)
	{
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
		if (c == '=')
		{
			padding = true;
			continue;
		}
		const int v = value(c);
		if (v < 0 || padding) return std::nullopt;
		bits = (bits << 6) | std::uint32_t(v);
		if (++count == 4)
		{
			out.push_back(std::uint8_t(bits >> 16));
			out.push_back(std::uint8_t(bits >> 8));
			out.push_back(std::uint8_t(bits));
			bits = 0;
			count = 0;
		}
	}
	if (count == 1) return std::nullopt;
	if (count == 2) out.push_back(std::uint8_t(bits >> 4));
	if (count == 3)
	{
		out.push_back(std::uint8_t(bits >> 10));
		out.push_back(std::uint8_t(bits >> 2));
	}
	return out;
}

} // anonymous namespace

bool signature_valid(std::string_view file, std::string_view signature, std::string_view public_key)
{
	const auto sig = base64_decode(signature);
	const auto key = base64_decode(public_key);
	if (!sig || !key || sig->size() != 64 || key->size() != 32) return false;

	// a UTF-8 path on every system, Windows included
	const std::u8string name(file.begin(), file.end());
	std::ifstream in(std::filesystem::path(name), std::ios::binary);
	if (!in) return false;

	// Ed25519: h = SHA-512(R || A || message), reduced mod L, then
	// [S]B = R + [h]A
	crypto_sha512_ctx hash;
	crypto_sha512_init(&hash);
	crypto_sha512_update(&hash, sig->data(), 32);
	crypto_sha512_update(&hash, key->data(), 32);
	std::vector<char> buffer(1 << 20);
	while (in)
	{
		in.read(buffer.data(), std::streamsize(buffer.size()));
		const std::streamsize got = in.gcount();
		if (got > 0)
			crypto_sha512_update(&hash, reinterpret_cast<const std::uint8_t *>(buffer.data()), std::size_t(got));
	}
	if (in.bad()) return false;
	std::array<std::uint8_t, 64> digest;
	crypto_sha512_final(&hash, digest.data());
	std::array<std::uint8_t, 32> reduced;
	crypto_eddsa_reduce(reduced.data(), digest.data());
	return crypto_eddsa_check_equation(sig->data(), key->data(), reduced.data()) == 0;
}

} // namespace pinesy::core::updates
