/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <gtest/gtest.h>

#include "GraphicsDriver/GraphicsDriver.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{

class ScopedGraphicsEnvVar
{
public:
	explicit ScopedGraphicsEnvVar(const char *value)
	{
		const char *existing = std::getenv("DEFINITIVE_GRAPHICS_DRIVER");
		if (existing != nullptr)
		{
			m_hadPrevious = true;
			m_previousValue = existing;
		}
		setEnvValue(value);
	}

	~ScopedGraphicsEnvVar()
	{
		if (m_hadPrevious)
		{
			setEnvValue(m_previousValue.c_str());
		}
		else
		{
			setEnvValue(nullptr);
		}
	}

private:
	static void setEnvValue(const char *value)
	{
#ifdef _WIN32
		_putenv_s("DEFINITIVE_GRAPHICS_DRIVER", value ? value : "");
#else
		if (value != nullptr)
		{
			setenv("DEFINITIVE_GRAPHICS_DRIVER", value, 1);
		}
		else
		{
			unsetenv("DEFINITIVE_GRAPHICS_DRIVER");
		}
#endif
	}

	bool m_hadPrevious = false;
	std::string m_previousValue;
};

class GraphicsDriverFactoryTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		Definitive::Graphics::resetGraphicsDriverStateForTesting();
	}

	void TearDown() override
	{
		Definitive::Graphics::resetGraphicsDriverStateForTesting();
	}
};

TEST_F(GraphicsDriverFactoryTest, RegisteredDriversSortedByPriorityAndIncludesNull)
{
	const auto &drivers = Definitive::Graphics::getRegisteredGraphicsDrivers();
	ASSERT_FALSE(drivers.empty());

	bool foundNull = false;
	for (size_t i = 0; i < drivers.size(); ++i)
	{
		ASSERT_NE(drivers[i], nullptr);
		EXPECT_NE(drivers[i]->requirement, nullptr);
		if (std::strcmp(drivers[i]->id, "null") == 0)
		{
			foundNull = true;
		}
		if (i > 0)
		{
			EXPECT_GE(drivers[i - 1]->defaultPriority, drivers[i]->defaultPriority);
		}
	}
	EXPECT_TRUE(foundNull);
}

TEST_F(GraphicsDriverFactoryTest, AvailableDriversStartsWithAutoAndExcludesNull)
{
	const std::vector<const char *> available = Definitive::Graphics::getAvailableGraphicsDrivers();
	ASSERT_FALSE(available.empty());
	EXPECT_STREQ(available.front(), "auto");

	const bool hasNull = std::any_of(available.begin(), available.end(), [](const char *id) {
		return id != nullptr && std::strcmp(id, "null") == 0;
	});
	EXPECT_FALSE(hasNull);

#ifdef SAGE_GFX_DXVK
	const bool hasDxvk = std::any_of(available.begin(), available.end(), [](const char *id) {
		return id != nullptr && std::strcmp(id, "dxvk") == 0;
	});
	EXPECT_TRUE(hasDxvk);
#endif
}

TEST_F(GraphicsDriverFactoryTest, SelectionPrecedenceAndAliases)
{
	ScopedGraphicsEnvVar envGuard(nullptr);

	// Default "auto" picks highest-priority compiled driver.
	const auto *defaultDesc = Definitive::Graphics::resolveGraphicsDriver();
	ASSERT_NE(defaultDesc, nullptr);
	EXPECT_STREQ(defaultDesc->id, Definitive::Graphics::getRegisteredGraphicsDrivers().front()->id);

	// Configured Options.ini value is honored when higher sources are unset.
	Definitive::Graphics::setConfiguredGraphicsDriver("null");
	EXPECT_STREQ(Definitive::Graphics::resolveGraphicsDriver()->id, "null");

	// Alias "none" maps to "null".
	Definitive::Graphics::setConfiguredGraphicsDriver("none");
	EXPECT_STREQ(Definitive::Graphics::resolveGraphicsDriver()->id, "null");

	// Environment variable overrides Options.ini (including setting back to "auto").
	{
		ScopedGraphicsEnvVar autoEnv("auto");
		EXPECT_STREQ(Definitive::Graphics::resolveGraphicsDriver()->id, defaultDesc->id);
	}

	// CLI -graphicsDriver overrides env var and Options.ini.
	{
		ScopedGraphicsEnvVar autoEnv("auto");
		Definitive::Graphics::setCommandLineGraphicsDriver("null");
		EXPECT_STREQ(Definitive::Graphics::resolveGraphicsDriver()->id, "null");
	}

	// Explicit preferredDriver argument overrides CLI.
	EXPECT_STREQ(Definitive::Graphics::resolveGraphicsDriver("auto")->id, defaultDesc->id);
}

TEST_F(GraphicsDriverFactoryTest, DisplayNamesForAutoAndKnownDrivers)
{
	EXPECT_STREQ(Definitive::Graphics::getGraphicsDriverDisplayName("auto"), "Auto (Default)");
	EXPECT_STREQ(Definitive::Graphics::getGraphicsDriverDisplayName("none"), "Null (Headless)");
	EXPECT_STREQ(Definitive::Graphics::getGraphicsDriverDisplayName("null"), "Null (Headless)");
#ifdef SAGE_GFX_DXVK
	EXPECT_NE(std::strcmp(Definitive::Graphics::getGraphicsDriverDisplayName("dxvk"), "dxvk"), 0);
#endif
}

TEST_F(GraphicsDriverFactoryTest, ProbeAndLastErrorDiagnostics)
{
	char reason[128] = "initial";
	EXPECT_TRUE(Definitive::Graphics::probeGraphicsDriver("null", reason, sizeof(reason)));
	EXPECT_STREQ(reason, "");

	EXPECT_FALSE(Definitive::Graphics::probeGraphicsDriver("nonexistent", reason, sizeof(reason)));
	EXPECT_NE(reason[0], '\0');

	EXPECT_NE(Definitive::Graphics::getLastGraphicsDriverError(), nullptr);
}

} // namespace
