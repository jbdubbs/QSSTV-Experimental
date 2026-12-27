#ifndef CATQUEUE_H
#define CATQUEUE_H

#include <functional>
#include <memory>
#include <thread>

/*!
  One thread that runs jobs one after another. rigControl gives it every Hamlib call: such a call returns only when the radio (or
  rigctld) answers or Hamlib's timeout runs out, which is 20 s for a rigctld that went quiet, and the window must not wait for that.

  Jobs run in the order they are posted, with two exceptions for keying the transmitter:
  - a PTT job goes ahead of a queued poll (reading the frequency can wait, keying cannot);
  - PTT off drops a PTT on that has not started yet (the transmission is over before the radio was asked), and is not queued a
    second time behind another PTT off.

  A job that hangs cannot be stopped. stop() therefore waits only so long and then leaves the thread to itself; what the thread
  works on is shared with the jobs, so nothing is destroyed under it.
*/
class catQueue
{
public:
  enum eKind {ORDINARY,POLL,PTT_ON,PTT_OFF};

  catQueue();
  ~catQueue();
  void post(eKind kind,std::function<void()> job);
  bool idle() const;          //!< nothing queued and nothing running
  bool pttOffPending() const; //!< a PTT off is queued or running: the radio may still be keyed
  bool stop(int ms);          //!< no new jobs; runs what is queued. False when that takes longer than \a ms.

private:
  struct shared;
  static void run(std::shared_ptr<shared> s);
  std::shared_ptr<shared> s;
  std::thread worker;
};

#endif // CATQUEUE_H
