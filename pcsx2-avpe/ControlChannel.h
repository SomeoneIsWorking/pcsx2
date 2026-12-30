// The way for the port's own checks and agents to give the running game commands. Fork-local; not for upstream PCSX2.
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace lucent::http
{
	class Server;
	struct Request;
	struct Response;
} // namespace lucent::http

namespace AVPE
{
	class HostPointerInput;

	// Closed in a player's start: only the argument --control=FILE opens it, and only beside -datapath, so never on the player's own data.
	// It listens on this computer alone, at a port of the moment. That and a key made for this one run go into the file, which only the
	// user who started the program may read. What has not the key gets no answer; a web page cannot send it. Nothing here reads
	// or writes the game's memory or calls its code by address, and only the clip is written to a file, the one it is told: there is
	// GameCommands, this window's mouse in a mission, the picture, the clip, the player's report and the end.
	class ControlChannel final
	{
	public:
		struct Host
		{
			// Done on the game's thread, among the player's keys, once it has time for them.
			std::function<void(std::function<void()> work)> in_the_game;
			// What the mouse of this window does in the game; for the game's thread.
			std::function<HostPointerInput&()> pointer;
			// Any thread: the letters as if the window's keyboard had typed them, for the form of a report.
			std::function<void(std::string text)> type;
			std::function<void()> quit;
		};

		explicit ControlChannel(Host host);
		~ControlChannel();

		// Whether it is open. Before the graphics start.
		bool Open(const std::string& file);

	private:
		lucent::http::Response Answer(const lucent::http::Request& request) const;

		Host m_host;
		std::string m_key;
		std::string m_file;
		std::unique_ptr<lucent::http::Server> m_server;
	};
} // namespace AVPE
