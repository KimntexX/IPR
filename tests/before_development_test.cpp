// The comparison's development without the network: one at a time, the latest wish served, a
// result no longer wanted dropped, a failure told, and what is at hand kept without decoding.
#include "BeforeDevelopment.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QPromise>

#include <iostream>
#include <memory>
#include <vector>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        std::cerr << "FAILED: " << message << '\n';
    return condition;
}

bool waitFor(const std::function<bool()> &condition, int milliseconds = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < milliseconds)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return condition();
}

ColorPipeline::WorkingImage proxyImage()
{
    QImage image(16, 12, QImage::Format_RGBA8888);
    image.fill(Qt::gray);
    return ColorPipeline::fromSourceImage(image);
}

// Developments the test finishes by hand.
struct FakeTasks
{
    struct Call
    {
        QString key;
        ImageCacheController::CancelToken cancel;
        std::shared_ptr<QPromise<ImageLoading::Result>> promise;
    };
    std::vector<Call> calls;

    BeforeDevelopment::Submit submit()
    {
        return [this](const QString &key, const ImageCacheController::CancelToken &cancel) {
            auto promise = std::make_shared<QPromise<ImageLoading::Result>>();
            promise->start();
            calls.push_back({key, cancel, promise});
            return promise->future();
        };
    }

    // Finishes call `index` under `key`, with an image or with an error.
    void finish(size_t index, const QString &key, bool withImage = true)
    {
        ImageLoading::Result result;
        result.cacheKey = key;
        if (withImage)
            result.editProxy = proxyImage();
        else
            result.error = QStringLiteral("no memory");
        Call &call = calls.at(index);
        call.promise->addResult(std::move(result));
        call.promise->finish();
    }
};

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    {
        // Wanted, developed, ready; wanted again under the same identity: nothing more.
        FakeTasks tasks;
        BeforeDevelopment before(tasks.submit());
        int ready = 0;
        QObject::connect(&before, &BeforeDevelopment::ready, [&] { ++ready; });
        before.want(QStringLiteral("a"));
        if (!check(tasks.calls.size() == 1 && tasks.calls[0].key == QStringLiteral("a") && before.proxy().isNull(),
                   "a wish starts a development")) return 1;
        tasks.finish(0, QStringLiteral("a"));
        if (!check(waitFor([&] { return ready == 1; }) && !before.proxy().isNull(), "its result is the before view")) return 1;
        before.want(QStringLiteral("a"));
        if (!check(tasks.calls.size() == 1 && !before.proxy().isNull(), "the same identity is not developed twice")) return 1;
    }
    {
        // A newer wish waits for the running development, which is cancelled; only the newer one serves.
        FakeTasks tasks;
        BeforeDevelopment before(tasks.submit());
        int ready = 0;
        QObject::connect(&before, &BeforeDevelopment::ready, [&] { ++ready; });
        before.want(QStringLiteral("a"));
        before.want(QStringLiteral("b"));
        before.want(QStringLiteral("c"));
        if (!check(tasks.calls.size() == 1 && tasks.calls[0].cancel->load(), "the running development is cancelled, not replaced"))
            return 1;
        tasks.finish(0, QStringLiteral("a"));
        if (!check(waitFor([&] { return tasks.calls.size() == 2; }) && tasks.calls[1].key == QStringLiteral("c") && ready == 0 &&
                       before.proxy().isNull(),
                   "then the latest wish starts, the former result dropped")) return 1;
        tasks.finish(1, QStringLiteral("c"));
        if (!check(waitFor([&] { return ready == 1; }) && !before.proxy().isNull(), "the latest wish is served")) return 1;
    }
    {
        // Dropped while developing: cancelled, its result never shown, nothing restarted.
        FakeTasks tasks;
        BeforeDevelopment before(tasks.submit());
        int ready = 0;
        QObject::connect(&before, &BeforeDevelopment::ready, [&] { ++ready; });
        before.want(QStringLiteral("a"));
        before.drop();
        if (!check(tasks.calls[0].cancel->load(), "a drop cancels the development")) return 1;
        tasks.finish(0, QStringLiteral("a"));
        if (!check(waitFor([&] { return !before.developing(); }) && ready == 0 && before.proxy().isNull() &&
                       tasks.calls.size() == 1,
                   "and its result is not shown")) return 1;
        // A wish then a drop while another runs: the pending wish is forgotten too.
        before.want(QStringLiteral("b"));
        before.want(QStringLiteral("c"));
        before.drop();
        tasks.finish(1, QStringLiteral("b"));
        if (!check(waitFor([&] { return !before.developing(); }) && tasks.calls.size() == 2 && ready == 0,
                   "a pending wish is dropped with the rest")) return 1;
    }
    {
        // A failure is told; a result under another identity is not taken.
        FakeTasks tasks;
        BeforeDevelopment before(tasks.submit());
        QString failure;
        int ready = 0;
        QObject::connect(&before, &BeforeDevelopment::failed, [&](const QString &error) { failure = error; });
        QObject::connect(&before, &BeforeDevelopment::ready, [&] { ++ready; });
        before.want(QStringLiteral("a"));
        tasks.finish(0, QStringLiteral("a"), false);
        if (!check(waitFor([&] { return !failure.isEmpty(); }) && failure == QStringLiteral("no memory") && before.proxy().isNull(),
                   "a failed development is told")) return 1;
        before.want(QStringLiteral("b"));
        tasks.finish(1, QStringLiteral("other"));
        if (!check(waitFor([&] { return !before.developing(); }) && ready == 0 && before.proxy().isNull(),
                   "a result of another identity is not taken")) return 1;
    }
    {
        // What is at hand serves without decoding, until another identity is wanted.
        FakeTasks tasks;
        BeforeDevelopment before(tasks.submit());
        before.keep(proxyImage(), QStringLiteral("a"));
        before.want(QStringLiteral("a"));
        if (!check(tasks.calls.empty() && !before.proxy().isNull(), "a kept development is not decoded again")) return 1;
        before.want(QStringLiteral("b"));
        if (!check(tasks.calls.size() == 1 && before.proxy().isNull(), "another identity drops it and develops")) return 1;
        tasks.finish(0, QStringLiteral("b"));
        if (!check(waitFor([&] { return !before.developing(); }), "the development ends")) return 1;
    }
    {
        // Without a way to develop, a wish does nothing.
        BeforeDevelopment before({});
        before.want(QStringLiteral("a"));
        if (!check(!before.developing() && before.proxy().isNull(), "no development without a task")) return 1;
    }
    std::cout << "before development tests passed\n";
    return 0;
}
