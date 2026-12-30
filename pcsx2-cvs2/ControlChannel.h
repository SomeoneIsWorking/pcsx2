// The way for the port's own checks and agents to give the running game commands.
#pragma once

#include "pcsx2-cvs2/PadHold.h"
#include "pcsx2-cvs2/Rehearsal.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace lucent::http
{
	class Server;
	struct Request;
	struct Response;
} // namespace lucent::http

namespace CVS2
{
	// Closed in a player's start: only the argument --control=FILE opens it, and only beside -datapath, so never on the player's own data.
	// It listens on this computer alone, at a port of the moment. That and a key made for this one run go into the file, which only the
	// user who started the program may read. What has not the key gets no answer.
	class ControlChannel final
	{
	public:
		struct Host
		{
			// Done on the game's thread at its next frame.
			std::function<void(std::function<void()> work)> in_the_game;
			std::function<void()> quit;
		};

		explicit ControlChannel(Host host);
		~ControlChannel();

		// Whether it is open.
		bool Open(const std::string& file);
		// The game's thread, once a frame.
		void Step();

	private:
		lucent::http::Response Answer(const lucent::http::Request& request);
		// The game's thread. Empty when it began.
		std::string Rehearse(const std::string& state, const std::string& list, const std::string& record);

		Host m_host;
		PadHold m_pads;
		std::unique_ptr<Rehearsal> m_rehearsal;
		std::atomic_bool m_rehearsing{false};
		std::string m_key;
		std::string m_file;
		std::unique_ptr<lucent::http::Server> m_server;
	};
} // namespace CVS2
