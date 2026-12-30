#include "pcsx2-avpe/ControlChannel.h"

#include <lucent/http_client.h>
#include <lucent/json.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>

// What a player would lose: any other program on the PC, or a web page, could play with their game.
TEST(ControlChannel, WithoutTheKeyOfThisRunNothingIsDone)
{
	const std::filesystem::path folder = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "control-channel";
	std::filesystem::create_directories(folder);
	const std::string file = (folder / "control.json").string();
	std::atomic_int quits = 0;
	std::optional<AVPE::ControlChannel> channel;
	channel.emplace().Use(AVPE::ControlChannel::Host{.in_the_game = [](const std::function<void()>&) { ADD_FAILURE() << "the game was asked"; }, .quit = [&quits] { quits++; }});
	ASSERT_TRUE(channel->Open(file));
#ifndef _WIN32
	EXPECT_EQ(std::filesystem::status(file).permissions(), std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
#endif

	std::ifstream in(file);
	std::string error;
	const std::optional<lucent::json::Value> told = lucent::json::parse(std::string(std::istreambuf_iterator<char>(in), {}), error);
	in.close();
	ASSERT_TRUE(told.has_value()) << error;
	const auto port = static_cast<std::uint16_t>(told->find("port")->integer().value());
	const std::string key = "X-AVPE-Key: " + *told->find("key")->string() + "\r\n";
	const lucent::net::Endpoint here{.address = 0x7F000001, .port = port};
	const auto ask = [&](const std::string_view headers) {
		lucent::http::FetchResult result;
		EXPECT_TRUE(lucent::http::fetch(here, {.method = "POST", .target = "/quit", .headers = headers, .body = ""}, result, error)) << error;
		return result.status;
	};
	EXPECT_EQ(ask(""), 403);
	EXPECT_EQ(ask("X-AVPE-Key: 0\r\n"), 403);
	EXPECT_EQ(quits, 0);
	EXPECT_EQ(ask(key), 202);
	EXPECT_EQ(quits, 1);
	channel.reset();
	EXPECT_FALSE(std::filesystem::exists(file));
}
