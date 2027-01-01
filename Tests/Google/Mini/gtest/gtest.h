// Definitive Edition: A small test library with the same macros as Google Test, as far as the tests here use them. Written for this project, so
// that the tests can be built without loading anything from the internet. cmake -DRTS_TESTS_USE_GOOGLETEST=ON takes the real library instead.
// Options of the program: --gtest_filter=pattern:pattern-excluded (with * and ?)  --gtest_list_tests  --gtest_brief=1 (shows only what failed)
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <iterator>
#include <mutex>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace testing
{
namespace internal
{
template <typename T, typename = void> struct IsStreamable : std::false_type {};
template <typename T> struct IsStreamable<T, std::void_t<decltype(std::declval<std::ostream&>() << std::declval<const T&>())>> : std::true_type {};
template <typename T, typename = void> struct IsContainer : std::false_type {};
template <typename T> struct IsContainer<T, std::void_t<decltype(std::begin(std::declval<const T&>())), decltype(std::end(std::declval<const T&>()))>> : std::true_type {};

template <typename T> void print(std::ostream& out, const T& value)
{
	using V = std::remove_cv_t<T>;
	if constexpr (std::is_same_v<V, bool>)
		out << (value ? "true" : "false");
	else if constexpr (std::is_same_v<V, std::nullptr_t>)
		out << "nullptr";
	else if constexpr (std::is_enum_v<V>)
		out << +static_cast<std::underlying_type_t<V>>(value);
	else if constexpr (std::is_integral_v<V>)
		out << +static_cast<std::conditional_t<std::is_signed_v<V>, long long, unsigned long long>>(value);
	else if constexpr (std::is_floating_point_v<V>)
	{
		out.precision(17);
		out << value;
	}
	else if constexpr (std::is_same_v<V, std::string> || std::is_same_v<std::decay_t<V>, char*> || std::is_same_v<std::decay_t<V>, const char*>)
	{
		if constexpr (std::is_pointer_v<V>)
			if (value == nullptr)
			{
				out << "nullptr";
				return;
			}
		out << '"' << value << '"';
	}
	else if constexpr (std::is_pointer_v<V>)
		out << "pointer " << std::hex << (std::uintptr_t)value << std::dec;
	else if constexpr (IsContainer<V>::value)
	{
		size_t number = 0;
		out << "{ ";
		for (auto it = std::begin(value); it != std::end(value) && number < 32; ++it, ++number)
		{
			print(out, *it);
			out << ' ';
		}
		out << (number == 32 ? "... }" : "}");
	}
	else if constexpr (IsStreamable<V>::value)
		out << value;
	else
	{
		const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
		char text[4];
		out << sizeof(V) << " bytes:";
		for (size_t i = 0; i < sizeof(V) && i < 32; ++i)
		{
			snprintf(text, sizeof(text), " %02X", bytes[i]);
			out << text;
		}
	}
}

template <typename T> std::string text(const T& value)
{
	std::ostringstream out;
	print(out, value);
	return out.str();
}

inline std::string text(const wchar_t* value)
{
	std::string result = value ? "L\"" : "nullptr";
	for (; value && *value; ++value)
		result += *value < 128 ? (char)*value : '?';
	return result + (value ? "\"" : "");
}
inline std::string text(wchar_t* value) { return text((const wchar_t*)value); }
inline std::string text(const std::wstring& value) { return text(value.c_str()); }
}

class Message
{
public:
	Message() = default;
	Message(const Message& other) { m_out << other.str(); }
	template <typename T> Message& operator<<(const T& value)
	{
		if constexpr (internal::IsStreamable<T>::value && !std::is_same_v<T, bool>)
			m_out << value;
		else
			m_out << internal::text(value);
		return *this;
	}
	Message& operator<<(const wchar_t* value) { m_out << internal::text(value); return *this; }
	std::string str() const { return m_out.str(); }

private:
	std::ostringstream m_out;
};

class AssertionResult
{
public:
	AssertionResult(const AssertionResult&) = default;
	template <typename T, typename = std::enable_if_t<!std::is_convertible_v<T, AssertionResult>>>
	explicit AssertionResult(const T& value) : m_ok(value ? true : false) {}
	explicit operator bool() const { return m_ok; }
	const std::string& message() const { return m_message; }
	template <typename T> AssertionResult& operator<<(const T& value)
	{
		m_message += (Message() << value).str();
		return *this;
	}

private:
	bool m_ok;
	std::string m_message;
};

inline AssertionResult AssertionSuccess() { return AssertionResult(true); }
inline AssertionResult AssertionFailure() { return AssertionResult(false); }

class Test
{
public:
	virtual ~Test() = default;
	static void SetUpTestSuite() {}
	static void TearDownTestSuite() {}
	static bool HasFatalFailure();
	static bool HasFailure();
	virtual void SetUp() {}
	virtual void TearDown() {}
	virtual void TestBody() = 0;
};

template <typename T> class TestWithParam : public Test
{
public:
	using ParamType = T;
	static const T& GetParam() { return *s_param; }
	static inline const T* s_param = nullptr;
};

template <typename T> struct TestParamInfo
{
	T param;
	size_t index;
};

template <typename... T> struct Types {};

template <typename C> auto ValuesIn(const C& values) { return std::vector<std::decay_t<decltype(*std::begin(values))>>(std::begin(values), std::end(values)); }
template <typename First, typename... T> std::vector<First> Values(First first, T... values) { return { first, static_cast<First>(values)... }; }

namespace internal
{
struct Entry
{
	std::string suite, name;
	std::function<Test*()> make;
};

struct State
{
	std::vector<Entry> entries;
	std::vector<std::function<void()>> expand; // the tests with parameters
	std::vector<std::string> trace;
	std::mutex mutex; // tests may use threads
	bool failed = false, fatal = false, skipped = false, brief = false, list = false;
	std::string filter = "*";
	std::string failures;
};

inline State& state()
{
	static State s;
	return s;
}

inline void addFailure(const char* file, int line, bool fatal, const std::string& what)
{
	State& s = state();
	std::lock_guard<std::mutex> lock(s.mutex);
	s.failed = true;
	s.fatal |= fatal;
	printf("%s(%d): error: %s\n", file, line, what.c_str());
	for (size_t i = s.trace.size(); i > 0; --i)
		printf("  with %s\n", s.trace[i - 1].c_str());
	fflush(stdout);
}

enum Kind { NOT_FATAL, FATAL, SKIP };

/// Takes the text behind the macro. The assignment has no value, so "return Report(...) = Message()" fits into every void function.
struct Report
{
	const char* file;
	int line;
	Kind kind;
	std::string what;
	void operator=(const Message& message) const
	{
		if (kind == SKIP)
		{
			state().skipped = true;
			printf("%s(%d): skipped: %s\n", file, line, message.str().c_str());
			return;
		}
		const std::string more = message.str();
		addFailure(file, line, kind == FATAL, what + (more.empty() ? "" : "\n  " + more));
	}
};

struct Trace
{
	explicit Trace(const std::string& what) { std::lock_guard<std::mutex> lock(state().mutex); state().trace.push_back(what); }
	~Trace() { std::lock_guard<std::mutex> lock(state().mutex); state().trace.pop_back(); }
	Trace(const Trace&) = delete;
};

#pragma warning(push)
#pragma warning(disable : 4018 4388 4389 4805) // the tests compare numbers of different types on purpose
#define MINITEST_COMPARE(name, op) \
	template <typename A, typename B> AssertionResult name(const char* left, const char* right, const A& a, const B& b) \
	{ \
		if (a op b) \
			return AssertionSuccess(); \
		return AssertionFailure() << "expected " << left << " " #op " " << right << ", but it is " << text(a) << " and " << text(b); \
	}
MINITEST_COMPARE(compareEQ, ==)
MINITEST_COMPARE(compareNE, !=)
MINITEST_COMPARE(compareLT, <)
MINITEST_COMPARE(compareLE, <=)
MINITEST_COMPARE(compareGT, >)
MINITEST_COMPARE(compareGE, >=)
#undef MINITEST_COMPARE
#pragma warning(pop)

inline AssertionResult compareText(const char* left, const char* right, const char* a, const char* b, bool equal)
{
	if ((a == b || (a && b && strcmp(a, b) == 0)) == equal)
		return AssertionSuccess();
	return AssertionFailure() << left << (equal ? " should be equal to " : " should differ from ") << right << ", but it is " << text(a) << " and " << text(b);
}
inline AssertionResult compareText(const char* left, const char* right, const wchar_t* a, const wchar_t* b, bool equal)
{
	if ((a == b || (a && b && wcscmp(a, b) == 0)) == equal)
		return AssertionSuccess();
	return AssertionFailure() << left << (equal ? " should be equal to " : " should differ from ") << right << ", but it is " << text(a) << " and " << text(b);
}

/// At most four representable numbers apart, like in Google Test.
template <typename T, typename Bits> AssertionResult compareReal(const char* left, const char* right, T a, T b)
{
	const auto order = [](T value) {
		Bits bits;
		memcpy(&bits, &value, sizeof(bits));
		const Bits sign = Bits(1) << (sizeof(Bits) * 8 - 1);
		return (bits & sign) ? Bits(~bits + 1) : Bits(bits | sign);
	};
	const Bits x = order(a), y = order(b);
	if (!std::isnan(a) && !std::isnan(b) && (x > y ? x - y : y - x) <= 4)
		return AssertionSuccess();
	return AssertionFailure() << "expected " << left << " to be equal to " << right << ", but it is " << text(a) << " and " << text(b);
}

inline AssertionResult compareNear(const char* left, const char* right, double a, double b, double distance)
{
	if (std::fabs(a - b) <= distance)
		return AssertionSuccess();
	return AssertionFailure() << left << " and " << right << " are " << std::fabs(a - b) << " apart, more than " << distance << ": " << text(a) << " and " << text(b);
}

inline bool add(const char* suite, const std::string& name, std::function<Test*()> make)
{
	state().entries.push_back({ suite, name, std::move(make) });
	return true;
}

template <template <typename> class T, typename... Args> bool addTyped(const char* suite, const char* name, Types<Args...>)
{
	int number = 0;
	(add(suite, std::string(name) + "/" + std::to_string(number++), [] { return static_cast<Test*>(new T<Args>); }), ...);
	return true;
}

template <typename Fixture> struct ParamSuite
{
	struct Body { std::string name; std::function<Test*()> make; };
	static inline std::vector<Body> s_bodies;
	static bool addBody(const char* name, std::function<Test*()> make)
	{
		s_bodies.push_back({ name, std::move(make) });
		return true;
	}
	template <typename NameOf> static bool addValues(const char* prefix, const char* suite, std::vector<typename Fixture::ParamType> values, NameOf nameOf)
	{
		state().expand.push_back([=] {
			static std::vector<std::vector<typename Fixture::ParamType>> kept;
			kept.reserve(64);
			kept.push_back(values);
			const auto& own = kept.back();
			for (const Body& body : s_bodies)
				for (size_t i = 0; i < own.size(); ++i)
					add((std::string(prefix) + "/" + suite).c_str(), body.name + "/" + nameOf(TestParamInfo<typename Fixture::ParamType>{ own[i], i }), [&own, i, make = body.make] {
						Fixture::s_param = &own[i];
						return make();
					});
		});
		return true;
	}
	static bool addValues(const char* prefix, const char* suite, std::vector<typename Fixture::ParamType> values)
	{
		return addValues(prefix, suite, std::move(values), [](const auto& info) { return std::to_string(info.index); });
	}
};

inline bool matches(const char* pattern, const char* name)
{
	if (*pattern == 0)
		return *name == 0;
	if (*pattern == '*')
		return matches(pattern + 1, name) || (*name && matches(pattern, name + 1));
	return *name && (*pattern == '?' || *pattern == *name) && matches(pattern + 1, name + 1);
}

inline bool isWanted(const std::string& name)
{
	const std::string& filter = state().filter;
	const size_t minus = filter.find('-');
	const auto any = [&](const std::string& patterns) {
		std::istringstream in(patterns);
		std::string pattern;
		while (std::getline(in, pattern, ':'))
			if (matches(pattern.c_str(), name.c_str()))
				return true;
		return false;
	};
	const std::string wanted = filter.substr(0, minus);
	return (wanted.empty() || any(wanted)) && (minus == std::string::npos || !any(filter.substr(minus + 1)));
}

inline void runBody(const Entry& entry)
{
	Test* test = nullptr;
	try
	{
		test = entry.make();
		test->SetUp();
		if (!state().fatal && !state().skipped)
			test->TestBody();
	}
	catch (const std::exception& error) { addFailure(__FILE__, __LINE__, true, std::string("exception: ") + error.what()); }
	catch (...) { addFailure(__FILE__, __LINE__, true, "unknown exception"); }
	try
	{
		if (test)
			test->TearDown();
		delete test;
	}
	catch (...) { addFailure(__FILE__, __LINE__, true, "exception while cleaning up"); }
}

/// A crash ends only the test, the others still run.
inline unsigned long runGuarded(const Entry& entry)
{
	__try { runBody(entry); }
	__except (GetExceptionCode() == 0xE06D7363 ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
	return 0;
}
}

inline bool Test::HasFatalFailure() { return internal::state().fatal; }
inline bool Test::HasFailure() { return internal::state().failed; }

template <typename Char> void InitGoogleTest(int* argc, Char** argv)
{
	for (int i = 1; argc && i < *argc; ++i)
	{
		if (strncmp(argv[i], "--gtest_filter=", 15) == 0)
			internal::state().filter = argv[i] + 15;
		else if (strcmp(argv[i], "--gtest_list_tests") == 0)
			internal::state().list = true;
		else if (strcmp(argv[i], "--gtest_brief=1") == 0)
			internal::state().brief = true;
	}
}
}

inline int RUN_ALL_TESTS()
{
	using namespace testing::internal;
	State& s = state();
	for (size_t i = 0; i < s.expand.size(); ++i)
		s.expand[i]();
	s.expand.clear();
	int numPassed = 0, numSkipped = 0;
	std::vector<std::string> failed;
	const auto begin = std::chrono::steady_clock::now();
	for (const Entry& entry : s.entries)
	{
		const std::string name = entry.suite + "." + entry.name;
		if (!isWanted(name))
			continue;
		if (s.list)
		{
			printf("%s\n", name.c_str());
			continue;
		}
		if (!s.brief)
			printf("[ RUN      ] %s\n", name.c_str());
		fflush(stdout);
		s.failed = s.fatal = s.skipped = false;
		const auto start = std::chrono::steady_clock::now();
		if (const unsigned long code = runGuarded(entry))
		{
			s.trace.clear();
			char crash[64];
			snprintf(crash, sizeof(crash), "the test crashed with code %08lX", code);
			addFailure(name.c_str(), 0, true, crash);
		}
		const int ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
		if (s.failed)
			failed.push_back(name);
		else
			++(s.skipped ? numSkipped : numPassed);
		if (!s.brief || s.failed)
			printf("[%s] %s (%d ms)\n", s.failed ? "  FAILED  " : s.skipped ? "  SKIPPED " : "       OK ", name.c_str(), ms);
		fflush(stdout);
	}
	if (s.list)
		return 0;
	printf("[==========] %d tests in %d ms\n[  PASSED  ] %d tests.\n", numPassed + numSkipped + (int)failed.size(),
		(int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count(), numPassed);
	if (numSkipped)
		printf("[  SKIPPED ] %d tests.\n", numSkipped);
	for (const std::string& name : failed)
		printf("[  FAILED  ] %s\n", name.c_str());
	fflush(stdout);
	return failed.empty() ? 0 : 1;
}

#define MINITEST_NAME(suite, name) suite##_##name##_Test
#define MINITEST_CLASS(suite, name, base) \
	class MINITEST_NAME(suite, name) : public base { public: void TestBody() override; }; \
	static const bool suite##_##name##_isAdded = ::testing::internal::add(#suite, #name, [] { return static_cast<::testing::Test*>(new MINITEST_NAME(suite, name)); }); \
	void MINITEST_NAME(suite, name)::TestBody()
#define TEST(suite, name) MINITEST_CLASS(suite, name, ::testing::Test)
#define TEST_F(fixture, name) MINITEST_CLASS(fixture, name, fixture)
#define TEST_P(fixture, name) \
	class MINITEST_NAME(fixture, name) : public fixture { public: void TestBody() override; }; \
	static const bool fixture##_##name##_isAdded = ::testing::internal::ParamSuite<fixture>::addBody(#name, [] { return static_cast<::testing::Test*>(new MINITEST_NAME(fixture, name)); }); \
	void MINITEST_NAME(fixture, name)::TestBody()
#define INSTANTIATE_TEST_SUITE_P(prefix, fixture, ...) static const bool prefix##_##fixture##_hasValues = ::testing::internal::ParamSuite<fixture>::addValues(#prefix, #fixture, __VA_ARGS__)
#define TYPED_TEST_SUITE(suite, ...) using suite##_AllTypes = __VA_ARGS__
#define TYPED_TEST(suite, name) \
	template <typename T> class MINITEST_NAME(suite, name) : public suite<T> { public: using TypeParam = T; void TestBody() override; }; \
	static const bool suite##_##name##_isAdded = ::testing::internal::addTyped<MINITEST_NAME(suite, name)>(#suite, #name, suite##_AllTypes()); \
	template <typename T> void MINITEST_NAME(suite, name)<T>::TestBody()

#define MINITEST_REPORT(kind, what) ::testing::internal::Report{ __FILE__, __LINE__, ::testing::internal::kind, what } = ::testing::Message()
#define MINITEST_JOIN2(a, b) a##b
#define MINITEST_JOIN(a, b) MINITEST_JOIN2(a, b)
// The switch keeps an "else" of the test away from the "if" in here.
#define MINITEST_EXPECT(result) switch (0) case 0: default: if (const ::testing::AssertionResult minitestResult = (result)) ; else MINITEST_REPORT(NOT_FATAL, minitestResult.message())
#define MINITEST_ASSERT(result) switch (0) case 0: default: if (const ::testing::AssertionResult minitestResult = (result)) ; else return MINITEST_REPORT(FATAL, minitestResult.message())
#define MINITEST_BOOL(value, wanted) ([&]() -> ::testing::AssertionResult { const ::testing::AssertionResult minitestValue(value); if (static_cast<bool>(minitestValue) == wanted) return ::testing::AssertionSuccess(); \
	return ::testing::AssertionFailure() << #value " should be " #wanted ". " << minitestValue.message(); }())

#define EXPECT_TRUE(value) MINITEST_EXPECT(MINITEST_BOOL(value, true))
#define ASSERT_TRUE(value) MINITEST_ASSERT(MINITEST_BOOL(value, true))
#define EXPECT_FALSE(value) MINITEST_EXPECT(MINITEST_BOOL(value, false))
#define ASSERT_FALSE(value) MINITEST_ASSERT(MINITEST_BOOL(value, false))
#define EXPECT_EQ(a, b) MINITEST_EXPECT(::testing::internal::compareEQ(#a, #b, a, b))
#define ASSERT_EQ(a, b) MINITEST_ASSERT(::testing::internal::compareEQ(#a, #b, a, b))
#define EXPECT_NE(a, b) MINITEST_EXPECT(::testing::internal::compareNE(#a, #b, a, b))
#define ASSERT_NE(a, b) MINITEST_ASSERT(::testing::internal::compareNE(#a, #b, a, b))
#define EXPECT_LT(a, b) MINITEST_EXPECT(::testing::internal::compareLT(#a, #b, a, b))
#define ASSERT_LT(a, b) MINITEST_ASSERT(::testing::internal::compareLT(#a, #b, a, b))
#define EXPECT_LE(a, b) MINITEST_EXPECT(::testing::internal::compareLE(#a, #b, a, b))
#define ASSERT_LE(a, b) MINITEST_ASSERT(::testing::internal::compareLE(#a, #b, a, b))
#define EXPECT_GT(a, b) MINITEST_EXPECT(::testing::internal::compareGT(#a, #b, a, b))
#define ASSERT_GT(a, b) MINITEST_ASSERT(::testing::internal::compareGT(#a, #b, a, b))
#define EXPECT_GE(a, b) MINITEST_EXPECT(::testing::internal::compareGE(#a, #b, a, b))
#define ASSERT_GE(a, b) MINITEST_ASSERT(::testing::internal::compareGE(#a, #b, a, b))
#define EXPECT_STREQ(a, b) MINITEST_EXPECT(::testing::internal::compareText(#a, #b, a, b, true))
#define ASSERT_STREQ(a, b) MINITEST_ASSERT(::testing::internal::compareText(#a, #b, a, b, true))
#define EXPECT_STRNE(a, b) MINITEST_EXPECT(::testing::internal::compareText(#a, #b, a, b, false))
#define EXPECT_FLOAT_EQ(a, b) MINITEST_EXPECT((::testing::internal::compareReal<float, std::uint32_t>(#a, #b, a, b)))
#define ASSERT_FLOAT_EQ(a, b) MINITEST_ASSERT((::testing::internal::compareReal<float, std::uint32_t>(#a, #b, a, b)))
#define EXPECT_DOUBLE_EQ(a, b) MINITEST_EXPECT((::testing::internal::compareReal<double, std::uint64_t>(#a, #b, a, b)))
#define EXPECT_NEAR(a, b, distance) MINITEST_EXPECT(::testing::internal::compareNear(#a, #b, a, b, distance))
#define EXPECT_THROW(statement, type) MINITEST_EXPECT(([&]() -> ::testing::AssertionResult { try { statement; } catch (const type&) { return ::testing::AssertionSuccess(); } \
	catch (...) { return ::testing::AssertionFailure() << #statement " threw something else than " #type; } return ::testing::AssertionFailure() << #statement " did not throw"; }()))
#define EXPECT_NO_THROW(statement) MINITEST_EXPECT(([&]() -> ::testing::AssertionResult { try { statement; } catch (...) { return ::testing::AssertionFailure() << #statement " threw"; } return ::testing::AssertionSuccess(); }()))
#define ADD_FAILURE() MINITEST_REPORT(NOT_FATAL, "failed")
#define FAIL() return MINITEST_REPORT(FATAL, "failed")
#define SUCCEED() ::testing::Message()
#define GTEST_SKIP() return MINITEST_REPORT(SKIP, "")
#define SCOPED_TRACE(message) const ::testing::internal::Trace MINITEST_JOIN(minitestTrace, __COUNTER__)((::testing::Message() << message).str())
