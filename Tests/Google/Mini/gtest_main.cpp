// Definitive Edition: main for test programs without an own one, see gtest/gtest.h
#include <gtest/gtest.h>

int main(int argc, char** argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
