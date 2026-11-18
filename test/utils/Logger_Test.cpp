#include "gtest/gtest.h"
#include <string>
#include "Logger.hpp"

class LoggerTest : public ::testing::Test {
  protected:
    void SetUp() override {
        saved_level = Logger::GetLogger()->GetLogLevel();
    }

    void TearDown() override {
        Logger::GetLogger()->SetLogLevel(saved_level);
    }

    static std::string capture(LogLevel threshold, LogLevel level, const std::string& msg) {
        Logger::GetLogger()->SetLogLevel(threshold);
        testing::internal::CaptureStderr();
        LOG(msg, level);
        return testing::internal::GetCapturedStderr();
    }

    LogLevel saved_level;
};

TEST_F(LoggerTest, DefaultLevelIsInfo)
{
    ASSERT_EQ(Logger::GetLogger()->GetLogLevel(), LogLevel::INFO);
    ASSERT_TRUE(Logger::GetLogger()->IsLoggingEnabled());
}

TEST_F(LoggerTest, LevelsMapToLoggingUtils)
{
#ifndef NGEN_QUIET
    EXPECT_EQ(capture(LogLevel::DEBUG, LogLevel::DEBUG, "d\n"), "DEBUG: d\n");
    EXPECT_EQ(capture(LogLevel::DEBUG, LogLevel::INFO, "i\n"), "INFO: i\n");
    EXPECT_EQ(capture(LogLevel::DEBUG, LogLevel::WARNING, "w\n"), "WARNING: w\n");
#endif
    EXPECT_EQ(capture(LogLevel::DEBUG, LogLevel::SEVERE, "s\n"), "ERROR: s\n");
    EXPECT_EQ(capture(LogLevel::DEBUG, LogLevel::FATAL, "f\n"), "CRITICAL: f\n");
}

TEST_F(LoggerTest, DefaultMessageLevelIsInfo)
{
    Logger::GetLogger()->SetLogLevel(LogLevel::INFO);
    testing::internal::CaptureStderr();
    LOG("message\n");
#ifndef NGEN_QUIET
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "INFO: message\n");
#else
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
#endif
}

TEST_F(LoggerTest, AppendsMissingNewline)
{
    EXPECT_EQ(capture(LogLevel::INFO, LogLevel::SEVERE, "no newline"), "ERROR: no newline\n");
    EXPECT_EQ(capture(LogLevel::INFO, LogLevel::SEVERE, ""), "ERROR: \n");
}

TEST_F(LoggerTest, FiltersBelowLevel)
{
    EXPECT_EQ(capture(LogLevel::INFO, LogLevel::DEBUG, "d\n"), "");
    EXPECT_EQ(capture(LogLevel::SEVERE, LogLevel::WARNING, "w\n"), "");
    EXPECT_EQ(capture(LogLevel::FATAL, LogLevel::SEVERE, "s\n"), "");
    EXPECT_EQ(capture(LogLevel::FATAL, LogLevel::FATAL, "f\n"), "CRITICAL: f\n");
}

TEST_F(LoggerTest, NoneDisablesLogging)
{
    Logger::GetLogger()->SetLogLevel(LogLevel::NONE);
    EXPECT_FALSE(Logger::GetLogger()->IsLoggingEnabled());
    EXPECT_EQ(capture(LogLevel::NONE, LogLevel::FATAL, "f\n"), "");
    // A message at level NONE is never emitted
    EXPECT_EQ(capture(LogLevel::DEBUG, LogLevel::NONE, "n\n"), "");
}

TEST_F(LoggerTest, LevelFirstOverloads)
{
    Logger::GetLogger()->SetLogLevel(LogLevel::INFO);

    testing::internal::CaptureStderr();
    LOG(LogLevel::SEVERE, std::string("string message"));
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "ERROR: string message\n");

    testing::internal::CaptureStderr();
    LOG(LogLevel::SEVERE, "formatted %s %d", "message", 42);
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "ERROR: formatted message 42\n");

    testing::internal::CaptureStderr();
    LOG(LogLevel::DEBUG, "filtered %d", 1);
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
}
