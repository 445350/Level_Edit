// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef WWPARALLEL_H
#define WWPARALLEL_H

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <vector>

#ifdef PARAM_EDITING_ON
#define WWPARALLEL_EDITOR_THREADS 1
#define WWPARALLEL_TLS thread_local
#else
#define WWPARALLEL_EDITOR_THREADS 0
#define WWPARALLEL_TLS
#endif

namespace WWParallel
{
	inline int & Thread_Count_Setting (void)
	{
		static int count = 0;
		return count;
	}

	inline int Default_Thread_Count (void)
	{
		unsigned hw = std::thread::hardware_concurrency ();
		return (hw > 1) ? int (hw) - 1 : 1;
	}

	inline int Get_Thread_Count (void)
	{
		int count = Thread_Count_Setting ();
		return (count > 0) ? count : Default_Thread_Count ();
	}

	inline void Set_Thread_Count (int count)
	{
		Thread_Count_Setting () = (count < 0) ? 0 : count;
	}

	inline bool & In_Worker_Flag (void)
	{
		static thread_local bool in_worker = false;
		return in_worker;
	}

	inline bool In_Worker (void) { return In_Worker_Flag (); }

	inline bool & In_Parallel_Flag (void)
	{
		static thread_local bool in_parallel = false;
		return in_parallel;
	}

	inline bool In_Parallel (void) { return In_Parallel_Flag (); }

	inline std::shared_mutex & Dynamic_Object_Lock (void)
	{
		static std::shared_mutex lock;
		return lock;
	}

	class PoolClass
	{
	public:
		typedef void (*JOB_FN) (void * context, int thread_index);

		~PoolClass (void)
		{
			{
				std::lock_guard<std::mutex> lock (Mutex);
				Stopping = true;
			}
			StartEvent.notify_all ();
			for (auto & thread : Threads) {
				thread.join ();
			}
		}

		void Run (int thread_count, JOB_FN job, void * context)
		{
			std::lock_guard<std::mutex> run_lock (RunMutex);
			int workers = thread_count - 1;
			{
				std::unique_lock<std::mutex> lock (Mutex);
				while ((int)Threads.size () < workers) {
					int thread_index = (int)Threads.size () + 1;
					Threads.emplace_back ([this, thread_index] () { Worker (thread_index); });
				}
				Job			= job;
				Context		= context;
				Workers		= workers;
				Remaining	= workers;
				Generation ++;
			}
			StartEvent.notify_all ();
			job (context, 0);
			std::unique_lock<std::mutex> lock (Mutex);
			DoneEvent.wait (lock, [this] () { return Remaining == 0; });
		}

	private:
		void Worker (int thread_index)
		{
			unsigned seen = 0;
			for (;;) {
				JOB_FN job = NULL;
				void * context = NULL;
				{
					std::unique_lock<std::mutex> lock (Mutex);
					StartEvent.wait (lock, [&] () { return Stopping || (Generation != seen && thread_index <= Workers); });
					if (Stopping) {
						return ;
					}
					seen		= Generation;
					job		= Job;
					context	= Context;
				}
				job (context, thread_index);
				{
					std::lock_guard<std::mutex> lock (Mutex);
					Remaining --;
				}
				DoneEvent.notify_one ();
			}
		}

		std::mutex						RunMutex;
		std::mutex						Mutex;
		std::condition_variable		StartEvent;
		std::condition_variable		DoneEvent;
		std::vector<std::thread>	Threads;
		JOB_FN							Job = NULL;
		void *							Context = NULL;
		int								Workers = 0;
		int								Remaining = 0;
		unsigned							Generation = 0;
		bool								Stopping = false;
	};

	inline PoolClass & Pool (void)
	{
		static PoolClass pool;
		return pool;
	}

	template <class BODY>
	void For (int begin, int end, const BODY & body)
	{
		int count = end - begin;
		int threads = Get_Thread_Count ();
		if (threads > count) {
			threads = count;
		}
		if (threads <= 1 || In_Parallel ()) {
			for (int index = begin; index < end; index ++) {
				body (index, 0);
			}
			return ;
		}

		struct JobStruct
		{
			const BODY *		Body;
			std::atomic<int>	Next;
			int					End;
		} job;
		job.Body	= &body;
		job.Next	= begin;
		job.End	= end;

		auto worker = [] (void * context, int thread_index) {
			JobStruct & job = *(JobStruct *)context;
			In_Worker_Flag () = (thread_index != 0);
			In_Parallel_Flag () = true;
			for (;;) {
				int index = job.Next.fetch_add (1);
				if (index >= job.End) {
					break;
				}
				(*job.Body) (index, thread_index);
			}
			In_Worker_Flag () = false;
			In_Parallel_Flag () = false;
		};
		Pool ().Run (threads, worker, &job);
	}
}

#endif
