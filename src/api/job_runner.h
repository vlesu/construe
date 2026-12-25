// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_util/thread.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace construe::api {

struct Job {
    enum class Kind { Regen, Preview, Export, Background };
    Kind kind = Kind::Regen;
    std::function<void(const Cancel*)> run;
    std::shared_ptr<Cancel> cancel;
};

class JobRunner {
public:
    JobRunner();
    ~JobRunner();
    JobRunner(const JobRunner&) = delete;
    JobRunner& operator=(const JobRunner&) = delete;

    void enqueue(Job job);
    bool waitIdle(int timeoutMs);
    void stop();

private:
    void loop();

    std::mutex mu_;
    std::condition_variable cv_;
    std::condition_variable idleCv_;
    std::deque<Job> queue_;
    bool busy_ = false;
    bool stop_ = false;
    WorkerThread worker_;
};

}
