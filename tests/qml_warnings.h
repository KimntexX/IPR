#ifndef IPR_TESTS_QML_WARNINGS_H
#define IPR_TESTS_QML_WARNINGS_H

#include <QString>
#include <QtGlobal>

#include <utility>

// Counts the Qt messages that contain a text (a QML "Binding loop detected"...) while it lives,
// still passing them to the previous handler; the destructor gives that handler back. One at a
// time: Qt has a single message handler.
class MessageCounter
{
public:
    explicit MessageCounter(QString text)
    {
        s_text = std::move(text);
        s_count = 0;
        s_previous = qInstallMessageHandler(&MessageCounter::handle);
    }
    ~MessageCounter() { qInstallMessageHandler(s_previous); }
    MessageCounter(const MessageCounter &) = delete;
    MessageCounter &operator=(const MessageCounter &) = delete;

    int count() const { return s_count; }

private:
    static void handle(QtMsgType type, const QMessageLogContext &context, const QString &message)
    {
        if (message.contains(s_text))
            ++s_count;
        if (s_previous)
            s_previous(type, context, message);
    }

    static inline QString s_text;
    static inline int s_count = 0;
    static inline QtMessageHandler s_previous = nullptr;
};

#endif // IPR_TESTS_QML_WARNINGS_H
