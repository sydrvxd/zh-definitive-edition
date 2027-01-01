/* Definitive Edition: sounds are unpacked on a thread of their own. */
#include "SampleLoader.h"

#include <atomic>
#include <chrono>
#include <gtest/gtest.h>

typedef Definitive::Audio::Miniaudio::SampleLoader<std::shared_ptr<int> > Loader;

static bool becomesReady(const Loader &loader, const std::string &key)
{
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	while (!loader.isReady(key)) {
		if (std::chrono::steady_clock::now() > end)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return true;
}

TEST(SampleLoaderTest, UnpacksOnAnotherThreadAndHandsOverOnce)
{
	Loader loader;
	std::thread::id worker;
	loader.start("a", [&] { worker = std::this_thread::get_id(); return std::make_shared<int>(7); });
	EXPECT_TRUE(loader.has("a"));
	ASSERT_TRUE(becomesReady(loader, "a"));
	std::shared_ptr<int> sample;
	ASSERT_TRUE(loader.take("a", sample));
	EXPECT_EQ(*sample, 7);
	EXPECT_NE(worker, std::this_thread::get_id());
	EXPECT_FALSE(loader.has("a"));
	EXPECT_FALSE(loader.take("a", sample));
}

TEST(SampleLoaderTest, WhoNeedsItAtOnceGetsItAndNothingRunsTwice)
{
	for (int round = 0; round < 200; ++round) {
		Loader loader;
		std::atomic<int> calls[8] = {};
		for (int i = 0; i < 8; ++i)
			loader.start(std::to_string(i), [&calls, i] { ++calls[i]; return std::make_shared<int>(i); });
		for (int i = 7; i >= 0; --i) { // the last ones have not begun, the first one may be running
			std::shared_ptr<int> sample;
			ASSERT_TRUE(loader.take(std::to_string(i), sample));
			ASSERT_TRUE(sample);
			ASSERT_EQ(*sample, i);
		}
		for (int i = 0; i < 8; ++i)
			ASSERT_EQ(calls[i], 1);
	}
}

TEST(SampleLoaderTest, ABrokenSoundIsReadyAndEmpty)
{
	Loader loader;
	loader.start("a", [] { return std::shared_ptr<int>(); });
	ASSERT_TRUE(becomesReady(loader, "a"));
	std::shared_ptr<int> sample = std::make_shared<int>(1);
	ASSERT_TRUE(loader.take("a", sample));
	EXPECT_FALSE(sample);
}

TEST(SampleLoaderTest, ClearFreesEverythingAndTheLoaderWorksAgain)
{
	const auto owned = std::make_shared<int>(1); // like the open file that a job holds
	Loader loader;
	for (int i = 0; i < 100; ++i)
		loader.start(std::to_string(i), [owned] { return std::make_shared<int>(*owned); });
	loader.clear();
	EXPECT_EQ(owned.use_count(), 1);
	EXPECT_FALSE(loader.has("99"));
	loader.start("b", [] { return std::make_shared<int>(2); });
	ASSERT_TRUE(becomesReady(loader, "b"));
}
