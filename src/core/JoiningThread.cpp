#include <cfx/core/JoiningThread.hpp>

#include <exception>
#include <utility>

namespace cfx {

JoiningThread::~JoiningThread() noexcept
{
    requestStop();
    if (worker.joinable())
    {
        try
        {
            worker.join();
        }
        catch (...)
        {
            std::terminate();
        }
    }
}

JoiningThread::JoiningThread(JoiningThread&& other) noexcept
    : worker(std::move(other.worker))
    , stopSource(std::move(other.stopSource))
{
}

JoiningThread& JoiningThread::operator=(JoiningThread&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }

    requestStop();
    if (worker.joinable())
    {
        try
        {
            worker.join();
        }
        catch (...)
        {
            std::terminate();
        }
    }

    worker = std::move(other.worker);
    stopSource = std::move(other.stopSource);
    return *this;
}

void JoiningThread::requestStop() noexcept
{
    stopSource.request_stop();
}

void JoiningThread::join()
{
    if (worker.joinable())
    {
        worker.join();
    }
}

bool JoiningThread::joinable() const noexcept
{
    return worker.joinable();
}

std::stop_token JoiningThread::getStopToken() const noexcept
{
    return stopSource.get_token();
}

std::thread::id JoiningThread::getId() const noexcept
{
    return worker.get_id();
}

}  // 命名空间 cfx
