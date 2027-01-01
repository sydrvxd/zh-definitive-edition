/*
**	Definitive Edition: Unpacks sounds on a thread of its own.
**
**	A spoken sentence takes 10 to 50 ms to unpack. On the main thread that was a visible stop of the picture for every sound that was heard for the
**	first time. Now the request waits one or two pictures until its sound is ready.
*/
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>

namespace Definitive
{
namespace Audio
{
namespace Miniaudio
{

template <typename Sample> class SampleLoader
{
public:
	typedef std::function<Sample()> Unpack;

	~SampleLoader() { clear(); }

	bool has(const std::string &key) const { return m_jobs.find(key) != m_jobs.end(); }

	void start(const std::string &key, Unpack unpack)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		if (m_jobs.size() >= MOST_JOBS) { // sounds that were stopped before they could be heard
			for (auto it = m_jobs.begin(); it != m_jobs.end(); )
				it = it->second->state == Job::DONE ? m_jobs.erase(it) : std::next(it);
		}
		const auto job = std::make_shared<Job>();
		job->unpack = std::move(unpack);
		m_jobs[key] = job;
		if (!m_thread.joinable()) {
			m_stop = false;
			try {
				m_thread = std::thread(&SampleLoader::work, this);
			} catch (const std::system_error &) {
				return; // take() does it then
			}
		}
		m_queue.push_back(job);
		m_wake.notify_one();
	}

	bool isReady(const std::string &key) const
	{
		const auto it = m_jobs.find(key);
		if (it == m_jobs.end())
			return true;
		std::lock_guard<std::mutex> lock(m_mutex);
		return it->second->state == Job::DONE || !m_thread.joinable();
	}

	// Hands the sound over. If it is needed before it is ready, this call unpacks it or waits for the thread.
	bool take(const std::string &key, Sample &sample)
	{
		const auto it = m_jobs.find(key);
		if (it == m_jobs.end())
			return false;
		const std::shared_ptr<Job> job = it->second;
		m_jobs.erase(it);
		std::unique_lock<std::mutex> lock(m_mutex);
		if (job->state == Job::WAITS) {
			job->state = Job::RUNS; // the thread passes over it
			lock.unlock();
			job->result = job->unpack();
		} else {
			m_finished.wait(lock, [&] { return job->state == Job::DONE; });
		}
		sample = std::move(job->result);
		return true;
	}

	void clear()
	{
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_stop = true;
			m_queue.clear();
		}
		m_wake.notify_all();
		if (m_thread.joinable())
			m_thread.join();
		m_jobs.clear();
	}

private:
	enum { MOST_JOBS = 64 };

	struct Job
	{
		enum State { WAITS, RUNS, DONE } state = WAITS;
		Unpack unpack;
		Sample result;
	};

	void work()
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		while (true) {
			m_wake.wait(lock, [this] { return m_stop || !m_queue.empty(); });
			if (m_stop)
				return;
			const std::shared_ptr<Job> job = m_queue.front();
			m_queue.pop_front();
			if (job->state != Job::WAITS)
				continue;
			job->state = Job::RUNS;
			lock.unlock();
			job->result = job->unpack();
			job->unpack = nullptr;
			lock.lock();
			job->state = Job::DONE;
			m_finished.notify_all();
		}
	}

	mutable std::mutex m_mutex; // for m_queue, m_stop and the state of the jobs
	std::condition_variable m_wake, m_finished;
	std::deque<std::shared_ptr<Job> > m_queue;
	std::unordered_map<std::string, std::shared_ptr<Job> > m_jobs; // only used by the main thread
	std::thread m_thread;
	bool m_stop = false;
};

} // namespace Miniaudio
} // namespace Audio
} // namespace Definitive
