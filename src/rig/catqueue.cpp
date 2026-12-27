#include "catqueue.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

struct catQueue::shared
{
  struct job
  {
    eKind kind;
    std::function<void()> run;
  };
  std::mutex mutex;
  std::condition_variable wake;   // something to do, or stop
  std::condition_variable over;   // the thread has ended
  std::deque<job> jobs;
  bool running=false;
  eKind runningKind=ORDINARY;
  bool stopping=false;
  bool ended=false;
};

catQueue::catQueue():s(std::make_shared<shared>())
{
  worker=std::thread(run,s);
}

catQueue::~catQueue()
{
  stop(3000);
}

void catQueue::run(std::shared_ptr<shared> s)
{
  std::unique_lock<std::mutex> lock(s->mutex);
  while(true)
    {
      s->wake.wait(lock,[&]{return s->stopping || !s->jobs.empty();});
      if(s->jobs.empty()) break;   // stopping, and all done
      shared::job next=std::move(s->jobs.front());
      s->jobs.pop_front();
      s->running=true;
      s->runningKind=next.kind;
      lock.unlock();
      next.run();
      next.run=nullptr;            // what the job holds is let go of outside the lock
      lock.lock();
      s->running=false;
    }
  s->ended=true;
  s->over.notify_all();
}

void catQueue::post(eKind kind,std::function<void()> job)
{
  std::lock_guard<std::mutex> lock(s->mutex);
  if(s->stopping) return;
  std::deque<shared::job> &q=s->jobs;
  if(kind==PTT_OFF)
    {
      q.erase(std::remove_if(q.begin(),q.end(),[](const shared::job &j){return j.kind==PTT_ON;}),q.end());
      for(auto it=q.rbegin();it!=q.rend();++it)
        {
          if(it->kind==POLL) continue;
          if(it->kind==PTT_OFF) return;
          break;
        }
    }
  auto before=q.end();
  if(kind==PTT_ON || kind==PTT_OFF)
    before=std::find_if(q.begin(),q.end(),[](const shared::job &j){return j.kind==POLL;});
  q.insert(before,shared::job{kind,std::move(job)});
  s->wake.notify_one();
}

bool catQueue::idle() const
{
  std::lock_guard<std::mutex> lock(s->mutex);
  return !s->running && s->jobs.empty();
}

bool catQueue::pttOffPending() const
{
  std::lock_guard<std::mutex> lock(s->mutex);
  if(s->running && s->runningKind==PTT_OFF) return true;
  return std::any_of(s->jobs.begin(),s->jobs.end(),[](const shared::job &j){return j.kind==PTT_OFF;});
}

bool catQueue::stop(int ms)
{
  if(!worker.joinable()) return true;
  std::unique_lock<std::mutex> lock(s->mutex);
  s->stopping=true;
  s->wake.notify_one();
  const bool done=s->over.wait_for(lock,std::chrono::milliseconds(ms),[&]{return s->ended;});
  lock.unlock();
  if(done) worker.join();
  else worker.detach();
  return done;
}
