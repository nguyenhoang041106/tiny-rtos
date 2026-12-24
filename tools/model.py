#!/usr/bin/env python3
"""Reference model of the scheduling rules in docs/design.md.

It is written from the rules, not from the kernel's code, and works
differently where it can: priority inheritance is recalculated for everybody
from scratch until nothing changes, where the kernel walks the chain of owners.
Time only passes inside "burn" and while everyone waits, one tick at a time.

A scenario is a dict: tasks (priority and list of ops), mutexes (inherit flags),
sems (initial, max), queue capacity and the number of ticks to run.
"""

OK, TIMEOUT, ERR_OWNER, ERR_DEADLOCK, ERR_FULL = 0, 1, 4, 5, 6
FOREVER = -1


class Task:
    def __init__(self, index, spec):
        self.index = index
        self.base = self.prio = spec["prio"]
        self.ops = spec["ops"]
        self.pc = 0
        self.state = "ready"  # ready, sleep, block, done
        self.wake_at = None
        self.order = 0        # when the current wait started
        self.queue = None     # wait queue it sits in
        self.mutex = None     # mutex it waits for
        self.burning = None   # ticks left of the current burn
        self.pending = None   # (status, value) still to be logged
        self.item = None      # queue item in flight


class Model:
    def __init__(self, scenario):
        self.tasks = [Task(i, t) for i, t in enumerate(scenario["tasks"])]
        self.inherit = scenario["mutexes"]
        self.owner = [None] * len(self.inherit)
        self.mwait = [[] for _ in self.inherit]
        self.count = [s[0] for s in scenario["sems"]]
        self.max = [s[1] for s in scenario["sems"]]
        self.swait = [[] for _ in self.count]
        self.capacity = scenario["capacity"]
        self.items = []
        self.senders, self.receivers = [], []
        self.horizon = scenario["horizon"]
        self.now = 0
        self.seq = 0
        self.ready = {}
        for t in self.tasks:
            self.ready.setdefault(t.prio, []).append(t)
        self.running = None
        self.ran = {}  # priority -> last task of it to have the CPU
        self.log = []
        self.stats = {"boost": 0, "chain": 0, "disinherit_on_timeout": 0,
                      "deadlock": 0, "mutex_handoff": 0, "queue_block": 0,
                      "timeout": 0}

    # ---- lists --------------------------------------------------------

    def top(self):
        for prio in sorted(self.ready, reverse=True):
            if self.ready[prio]:
                return self.ready[prio][0]
        return None

    def enqueue(self, queue, task):
        at = 0
        while at < len(queue) and queue[at].prio >= task.prio:
            at += 1
        queue.insert(at, task)
        task.queue = queue

    def block(self, task, queue, timeout):
        self.ready[task.prio].remove(task)
        task.state = "block" if queue is not None else "sleep"
        if queue is not None:
            self.enqueue(queue, task)
        self.seq += 1
        task.order = self.seq
        task.wake_at = None if timeout == FOREVER else self.now + timeout

    def wake(self, task, status, value=0):
        if task.queue is not None:
            task.queue.remove(task)
            task.queue = None
        task.mutex = None
        task.wake_at = None
        task.state = "ready"
        task.pending = (status, value)
        self.ready.setdefault(task.prio, []).append(task)

    # ---- priority inheritance -----------------------------------------

    def recompute(self):
        want = {t: t.base for t in self.tasks}
        changed = True
        while changed:
            changed = False
            for m, owner in enumerate(self.owner):
                if owner is None or not self.inherit[m]:
                    continue
                for waiter in self.mwait[m]:
                    if want[waiter] > want[owner]:
                        want[owner] = want[waiter]
                        changed = True
        # Apply along the chain: a waiter moves before its owner is judged.
        for task in self.tasks:
            new = want[task]
            if new == task.prio or task.state == "done":
                continue
            if new > task.prio:
                self.stats["boost"] += 1
                if any(self.owner[m] is not None and self.owner[m] is not task
                       and task in self.mwait[m] for m in range(len(self.owner))):
                    self.stats["chain"] += 1
            if task.state == "ready":
                lowered = task is self.running and new < task.prio
                self.ready[task.prio].remove(task)
                task.prio = new
                level = self.ready.setdefault(new, [])
                level.insert(0 if lowered else len(level), task)
            else:
                task.prio = new
                if task.queue is not None:
                    queue = task.queue
                    queue.remove(task)
                    self.enqueue(queue, task)

    def cycle(self, mutex, me):
        t = self.owner[mutex]
        while t is not None and t is not me:
            t = self.owner[t.mutex] if t.mutex is not None else None
        return t is me

    # ---- one operation ------------------------------------------------

    def start(self, t, op):
        """Performs the running task's next operation. Leaves either a pending
        result, a burn, or a task that is no longer ready."""
        kind, a, b = op
        if kind == "burn":
            t.burning = a
        elif kind == "sleep":
            self.block(t, None, a)
        elif kind == "yield":
            level = self.ready[t.prio]
            level.remove(t)
            level.append(t)
            t.pending = (OK, 0)
        elif kind == "lock":
            if self.owner[a] is None:
                self.owner[a] = t
                t.pending = (OK, 0)
            elif self.owner[a] is t:
                t.pending = (ERR_DEADLOCK, 0)
            elif b == 0:
                t.pending = (TIMEOUT, 0)
            elif self.cycle(a, t):
                self.stats["deadlock"] += 1
                t.pending = (ERR_DEADLOCK, 0)
            else:
                t.mutex = a
                self.block(t, self.mwait[a], b)
                self.recompute()
        elif kind == "unlock":
            if self.owner[a] is not t:
                t.pending = (ERR_OWNER, 0)
            else:
                self.owner[a] = None
                if self.mwait[a]:
                    self.stats["mutex_handoff"] += 1
                    waiter = self.mwait[a][0]
                    self.wake(waiter, OK)
                    self.owner[a] = waiter
                self.recompute()
                t.pending = (OK, 0)
        elif kind == "wait":
            if self.count[a] > 0:
                self.count[a] -= 1
                t.pending = (OK, 0)
            elif b == 0:
                t.pending = (TIMEOUT, 0)
            else:
                self.block(t, self.swait[a], b)
        elif kind == "post":
            status = OK
            if self.swait[a]:
                self.wake(self.swait[a][0], OK)
            elif self.count[a] < self.max[a]:
                self.count[a] += 1
            else:
                status = ERR_FULL
            t.pending = (status, 0)
        elif kind == "send":
            if self.receivers:
                self.wake(self.receivers[0], OK, a)
            elif len(self.items) < self.capacity:
                self.items.append(a)
            elif b == 0:
                t.pending = (TIMEOUT, 0)
                return
            else:
                self.stats["queue_block"] += 1
                t.item = a
                self.block(t, self.senders, b)
                return
            t.pending = (OK, 0)
        elif kind == "recv":
            if self.items:
                value = self.items.pop(0)
                if self.senders:
                    sender = self.senders[0]
                    self.items.append(sender.item)
                    self.wake(sender, OK)
                t.pending = (OK, value)
            elif b == 0:
                t.pending = (TIMEOUT, 0)
            else:
                self.stats["queue_block"] += 1
                self.block(t, self.receivers, b)
        elif kind == "setprio":
            target = self.tasks[a]
            if target.state != "done":
                target.base = b
                self.recompute()
            t.pending = (OK, 0)
        else:
            raise ValueError(kind)

    def record(self, t):
        status, value = t.pending
        self.log.append("L %d %d %d %d %d %s" % (
            self.now, t.index, t.pc, status, value,
            " ".join(str(x.prio) for x in self.tasks)))
        t.pending = None
        t.pc += 1

    # ---- time ----------------------------------------------------------

    def run_until_time_must_pass(self):
        while True:
            t = self.top()
            if t is not self.running:
                for x in (self.running, t):
                    if x is not None:
                        self.ran[x.prio] = x
            self.running = t
            if t is None:
                return
            if t.burning is not None:
                if t.burning > 0:
                    return
                t.burning = None
                t.pending = (OK, 0)
            if t.pending is not None:
                self.record(t)
            elif t.pc < len(t.ops):
                self.start(t, t.ops[t.pc])
            else:
                self.ready[t.prio].remove(t)
                t.state = "done"

    def tick(self):
        running = self.running
        self.now += 1
        if running is not None and running.burning is not None:
            running.burning -= 1
        due = sorted((t for t in self.tasks
                      if t.wake_at is not None and t.wake_at <= self.now),
                     key=lambda t: (t.wake_at, t.order))
        for t in due:
            waited_for = t.mutex
            was_sleeping = t.state == "sleep"
            if not was_sleeping:
                self.stats["timeout"] += 1
            self.wake(t, OK if was_sleeping else TIMEOUT)
            if waited_for is not None:
                before = self.owner[waited_for].prio
                self.recompute()
                if self.owner[waited_for].prio < before:
                    self.stats["disinherit_on_timeout"] += 1
        # End the slice of every task that has had the CPU since the last
        # tick and is still first at its priority.
        if running is not None:
            self.ran[running.prio] = running
        for prio, t in self.ran.items():
            level = self.ready[prio]
            if level and level[0] is t:
                level.append(level.pop(0))
        self.ran = {}

    def run(self):
        self.run_until_time_must_pass()
        while self.now < self.horizon - 1:
            self.tick()
            self.run_until_time_must_pass()
        self.tick()  # the controller wakes and stops the run here
        self.log.append("END " + " ".join(
            "%s:%d" % (t.state, t.prio) for t in self.tasks))
        self.log.append("OWN " + " ".join(
            str(-1 if o is None else o.index) for o in self.owner))
        return self.log
