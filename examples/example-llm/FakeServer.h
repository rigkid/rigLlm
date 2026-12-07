#pragma once

#include <atomic>
#include <cstdint>
#include <thread>

/**
 * @brief Tiny loopback stand-in for an OpenAI-compatible engine, for the trunk self-test.
 * @details Answers POST /v1/chat/completions. With `stream` it sends server-sent events through
 * chunked transfer, cut at awkward byte positions. If the request carries `tools` and no `tool`
 * message yet it asks for an `ecs_list_entities` call; otherwise it answers text. A request with
 * `response_format` gets a `rig.llm.model` JSON object. Not a model: it exists to prove the
 * client, the decoder, and the tool loop without downloading one.
 */
class FakeServer {
  public:
	~FakeServer();
	bool start();
	void stop();
	std::uint16_t port() const { return m_port; }
	int requests() const { return m_requests; }

  private:
	void run();

	std::thread m_thread;
	std::atomic<bool> m_stop{false};
	std::atomic<int> m_requests{0};
	std::uint16_t m_port = 0;
	long long m_listen = -1;
};
