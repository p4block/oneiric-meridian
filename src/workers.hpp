#pragma once

#include <algorithm>
#include <future>
#include <thread>
#include <vector>

namespace worlds {
// The Android NDK's libc++ lacks std::jthread. Wait on every worker before
// returning its captured data, including when a task throws.
template<class Work> void parallelSlices(Work run) {
    const int workers=std::clamp(int(std::thread::hardware_concurrency()/2),1,8);
    std::vector<std::future<void>> tasks;
    for(int i=1;i<workers;++i)
        tasks.emplace_back(std::async(std::launch::async,[&,i]{ run(i,workers); }));
    run(0,workers);
    for(auto& task:tasks) task.get();
}
} // namespace worlds
