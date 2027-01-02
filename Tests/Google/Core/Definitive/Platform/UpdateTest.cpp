// The text of the website that tells about a new version, see Platform/Update.h. Nobody without the private key may change a single letter of it.

#include "Platform/Update.h"

#include <gtest/gtest.h>

#include <random>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

using Definitive::Platform::readUpdate;
using Definitive::Platform::UpdateNews;

namespace
{
/// A pair of keys only for the test
struct Signer
{
	BCRYPT_KEY_HANDLE handle = nullptr;
	unsigned char key[64] = {};

	Signer()
	{
		struct { BCRYPT_ECCKEY_BLOB head; unsigned char point[64]; } blob = {};
		ULONG size = 0;
		BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &handle, 256, 0);
		BCryptFinalizeKeyPair(handle, 0);
		BCryptExportKey(handle, nullptr, BCRYPT_ECCPUBLIC_BLOB, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), &size, 0);
		memcpy(key, blob.point, sizeof(key));
	}
	~Signer() { BCryptDestroyKey(handle); }

	std::string sign(std::string text) const
	{
		unsigned char hash[32], signature[64];
		ULONG size = 0;
		BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(text.data()), static_cast<ULONG>(text.size()), hash, sizeof(hash));
		BCryptSignHash(handle, nullptr, hash, sizeof(hash), signature, sizeof(signature), &size, 0);
		std::string digits;
		for (const unsigned char byte : signature)
		{
			digits += "0123456789abcdef"[byte >> 4];
			digits += "0123456789abcdef"[byte & 15];
		}
		return digits + "\n" + text;
	}
};

const std::string HASH(64, 'a');
std::string make(const std::string &version, const std::string &address = "https://zh-definitive.de/setup.exe", const std::string &size = "136200192", const std::string &hash = HASH)
{
	return "ZH Definitive Edition update 1\nversion " + version + "\nsetup " + address + "\nsize " + size + "\nsha256 " + hash + "\n";
}
} // namespace

TEST(Update, ReadsNewerVersion)
{
	const Signer signer;
	UpdateNews news;
	ASSERT_TRUE(readUpdate(signer.sign(make("0.10.2-000123")), signer.key, "0.9.11", news));
	EXPECT_EQ(news.version, "0.10.2-000123");
	EXPECT_EQ(news.address, "https://zh-definitive.de/setup.exe");
	EXPECT_EQ(news.size, 136200192u);
	EXPECT_EQ(news.hash, HASH);
	EXPECT_TRUE(readUpdate(signer.sign(make("0.10.2-000123") + "more of a later version\n"), signer.key, "0.9.11", news));
}

TEST(Update, NeverOffersSameOrOlderVersion)
{
	const Signer signer;
	UpdateNews news;
	for (const char *version : {"0.3.1-999999", "0.3.0-999999", "0.2.9-999999", "0.0.999-999999"})
		EXPECT_FALSE(readUpdate(signer.sign(make(version)), signer.key, "0.3.1", news)) << version;
	EXPECT_TRUE(readUpdate(signer.sign(make("1.0.0-000001")), signer.key, "0.3.1", news));
}

TEST(Update, RefusesEveryChange)
{
	const Signer signer, other;
	const std::string good = signer.sign(make("0.3.2-123456"));
	UpdateNews news;
	ASSERT_TRUE(readUpdate(good, signer.key, "0.3.1", news));
	EXPECT_FALSE(readUpdate(other.sign(make("0.3.2-123456")), signer.key, "0.3.1", news));
	for (size_t i = 0; i < good.size(); ++i)
		for (const int bit : {1, 32})
		{
			std::string changed = good;
			changed[i] = static_cast<char>(changed[i] ^ bit);
			EXPECT_FALSE(readUpdate(changed, signer.key, "0.3.1", news)) << i;
			EXPECT_FALSE(readUpdate(good.substr(0, i), signer.key, "0.3.1", news)) << i;
		}
	EXPECT_FALSE(readUpdate(good + "x", signer.key, "0.3.1", news));
	EXPECT_FALSE(readUpdate(std::string(128, '0') + good.substr(128), signer.key, "0.3.1", news));
	EXPECT_FALSE(readUpdate(signer.sign(make("0.3.2-123456") + std::string(5000, 'x')), signer.key, "0.3.1", news));
	std::mt19937 random(7);
	for (int i = 0; i < 300; ++i)
	{
		std::string noise(random() % 600, 0);
		for (char &c : noise)
			c = static_cast<char>(random());
		EXPECT_FALSE(readUpdate(noise, signer.key, "0.3.1", news));
	}
}

TEST(Update, RefusesWrongFormsEvenWithSignature)
{
	const Signer signer;
	UpdateNews news;
	const auto isGood = [&](const std::string &text) { return readUpdate(signer.sign(text), signer.key, "0.3.1", news); };
	for (const char *version : {"0.3.2", "0.3.2-12 45", "0.3.2-123456.", "0.3.-2-123456", "..\\..\\0.3.2-1", "0.3.2-1234567890123456789", "", "x"})
		EXPECT_FALSE(isGood(make(version))) << version;
	for (const char *address : {"http://zh-definitive.de/setup.exe", "file:///C:/x.exe", "https://a b", "https://a\"b", "", "http://127.0.0.1.evil.example/x"})
		EXPECT_FALSE(isGood(make("0.3.2-123456", address))) << address;
	for (const char *size : {"0", "-1", "x", "99999999999"})
		EXPECT_FALSE(isGood(make("0.3.2-123456", "https://a/b", size))) << size;
	for (const std::string &hash : {std::string(63, 'a'), std::string(65, 'a'), std::string(64, 'g'), std::string()})
		EXPECT_FALSE(isGood(make("0.3.2-123456", "https://a/b", "100", hash))) << hash;
	EXPECT_FALSE(isGood("version 0.3.2-123456\n"));
	EXPECT_FALSE(isGood(""));
}
#endif
