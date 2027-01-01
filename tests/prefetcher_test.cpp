#include "Prefetcher.h"

#include "ColorPipeline.h"
#include "controlled_memory.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPromise>
#include <QTemporaryDir>

#include <iostream>
#include <memory>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace {

bool check(bool condition, const char *message)
{
    if (condition)
        return true;
    std::cerr << "FAILED: " << message << '\n';
    return false;
}

bool waitFor(const std::function<bool()> &condition, int milliseconds = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < milliseconds)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return condition();
}

// A development the test finishes by hand.
struct FakeTasks
{
    struct Call
    {
        QString file;
        ImageCacheController::CancelToken cancel;
        std::shared_ptr<ImageLoading::Result> transfer;
        std::shared_ptr<QPromise<ImageLoading::Result>> promise;
    };
    std::vector<Call> calls;

    Prefetcher::Submit submit()
    {
        return [this](const QString &file, const ImageCacheController::CancelToken &cancel,
                      const std::shared_ptr<ImageLoading::Result> &transfer) {
            auto promise = std::make_shared<QPromise<ImageLoading::Result>>();
            promise->start();
            calls.push_back({file, cancel, transfer, promise});
            return promise->future();
        };
    }

    // Finishes the last development with a small image under `key`.
    void finish(const QString &key)
    {
        ImageLoading::Result result;
        QImage image(16, 12, QImage::Format_RGBA8888);
        image.fill(Qt::gray);
        result.image = ColorPipeline::fromSourceImage(image);
        result.editProxy = ColorPipeline::sharedCopy(result.image);
        result.cacheKey = key;
        Call &call = calls.back();
        call.promise->addResult(std::move(result));
        call.promise->finish();
    }
};

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList files{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};

    {
        // The photo after, then the one before; each development lands in the cache.
        ImageCacheController cache(nullptr, controlledMemory);
        FakeTasks tasks;
        Prefetcher prefetcher(cache, tasks.submit(), [] { return true; });
        prefetcher.plan(files, QStringLiteral("b"));
        if (!check(waitFor([&] { return tasks.calls.size() == 1; }) && tasks.calls[0].file == QStringLiteral("c"),
                   "the next photo first")) return 1;
        tasks.finish(QStringLiteral("key-c"));
        if (!check(waitFor([&] { return tasks.calls.size() == 2; }) && tasks.calls[1].file == QStringLiteral("a") &&
                       cache.count() == 1,
                   "then the previous one, the first kept in the cache")) return 1;
        prefetcher.cancel();
        tasks.finish(QStringLiteral("key-a"));
        if (!check(tasks.calls[1].cancel->load() && waitFor([&] { return prefetcher.future().isFinished(); }) &&
                       !waitFor([&] { return cache.count() > 1; }, 300),
                   "a cancelled development is not kept")) return 1;
    }
    {
        // Moving backwards: the photo before first, then the one after.
        ImageCacheController cache(nullptr, controlledMemory);
        FakeTasks tasks;
        Prefetcher prefetcher(cache, tasks.submit(), [] { return true; });
        prefetcher.plan(files, QStringLiteral("b"), -1);
        if (!check(waitFor([&] { return tasks.calls.size() == 1; }) && tasks.calls[0].file == QStringLiteral("a"),
                   "the previous photo first when moving backwards")) return 1;
        prefetcher.cancel();
        tasks.finish(QStringLiteral("key-a"));
        waitFor([&] { return prefetcher.future().isFinished(); });
    }
    {
        // An opening of the photo being prefetched takes it over; another one cancels it.
        ImageCacheController cache(nullptr, controlledMemory);
        FakeTasks tasks;
        Prefetcher prefetcher(cache, tasks.submit(), [] { return true; });
        prefetcher.plan(files, QStringLiteral("a"));
        if (!check(waitFor([&] { return tasks.calls.size() == 1; }), "the neighbour starts")) return 1;
        const Prefetcher::Handover other = prefetcher.handOver(QStringLiteral("c"));
        if (!check(!other.transfer && tasks.calls[0].cancel->load(), "another photo cancels the prefetch")) return 1;
        // A cancelled development holds its place until its task ends.
        prefetcher.plan(files, QStringLiteral("a"));
        if (!check(!waitFor([&] { return tasks.calls.size() == 2; }, 500), "nothing starts beside a running task"))
            return 1;
        tasks.finish(QStringLiteral("key-cancelled"));
        if (!check(waitFor([&] { return prefetcher.future().isFinished(); }) && cache.count() == 0,
                   "the cancelled result is not kept")) return 1;
        prefetcher.plan(files, QStringLiteral("a"));
        if (!check(waitFor([&] { return tasks.calls.size() == 2; }), "a new plan starts again")) return 1;
        const Prefetcher::Handover same = prefetcher.handOver(QStringLiteral("b"));
        tasks.finish(QStringLiteral("key-b"));
        if (!check(same.transfer == tasks.calls[1].transfer && !tasks.calls[1].cancel->load() &&
                       waitFor([&] { return same.future.isFinished(); }) &&
                       !waitFor([&] { return cache.count() > 0; }, 300),
                   "the same photo takes the development over, which then skips the cache")) return 1;
    }
    {
        // Nothing starts while the editor is busy or under memory pressure, until it resumes.
        ImageCacheController cache(nullptr, controlledMemory);
        FakeTasks tasks;
        bool idle = false;
        Prefetcher prefetcher(cache, tasks.submit(), [&idle] { return idle; });
        prefetcher.plan(files, QStringLiteral("b"));
        if (!check(!waitFor([&] { return !tasks.calls.empty(); }, 500), "nothing starts while busy")) return 1;
        idle = true;
        prefetcher.start();
        if (!check(tasks.calls.size() == 1, "an idle editor starts it")) return 1;
        prefetcher.suspend();
        if (!check(prefetcher.suspended() && tasks.calls[0].cancel->load(), "pressure cancels and suspends")) return 1;
        if (!check(prefetcher.resume() && !prefetcher.suspended() && !prefetcher.resume(), "resume says it was suspended"))
            return 1;
        tasks.finish(QStringLiteral("key"));
        // A photo outside the list plans nothing.
        prefetcher.plan(files, QStringLiteral("z"));
        if (!check(!waitFor([&] { return tasks.calls.size() > 1; }, 500), "an unknown photo plans nothing")) return 1;
    }
#if defined(Q_OS_WIN)
    {
        // A neighbour kept online by a synced folder is skipped; the other one is still developed.
        QTemporaryDir folder;
        if (!check(folder.isValid(), "temporary folder")) return 1;
        QStringList photos;
        for (const char *name : {"before.cr3", "open.cr3", "after.cr3"}) {
            photos.append(folder.filePath(QString::fromLatin1(name)));
            QFile file(photos.back());
            if (!check(file.open(QIODevice::WriteOnly) && file.write("raw") == 3, "a photo is written")) return 1;
        }
        const auto after = reinterpret_cast<const wchar_t *>(photos[2].utf16());
        const DWORD attributes = GetFileAttributesW(after);
        if (!check(attributes != INVALID_FILE_ATTRIBUTES
                       && SetFileAttributesW(after, attributes | FILE_ATTRIBUTE_OFFLINE), "the photo is marked online"))
            return 1;
        ImageCacheController cache(nullptr, controlledMemory);
        FakeTasks tasks;
        Prefetcher prefetcher(cache, tasks.submit(), [] { return true; });
        prefetcher.plan(photos, photos[1]);
        const bool started = waitFor([&] { return tasks.calls.size() == 1; });
        const bool skipped = started && tasks.calls[0].file == photos[0]
                          && !waitFor([&] { return tasks.calls.size() > 1; }, 500);
        prefetcher.cancel();
        if (started) tasks.finish(QStringLiteral("before"));
        SetFileAttributesW(after, attributes);
        if (!check(skipped, "a photo kept online is not prefetched")) return 1;
    }
#endif
    std::cout << "prefetcher tests passed\n";
    return 0;
}
