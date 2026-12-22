// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs work on another thread, then done on the thread of context, unless that is gone.
#pragma once

#include <QObject>
#include <QRunnable>
#include <QThreadPool>

#include <functional>

class Task : public QObject, public QRunnable
{
    Q_OBJECT
public:
    static void run(QThreadPool *pool, QObject *context, std::function<void()> work, std::function<void()> done)
    {
        Task *t = new Task;
        t->m_work = std::move(work);
        connect(t, &Task::finished, context, std::move(done), Qt::QueuedConnection);
        pool->start(t);
    }
    void run() override
    {
        m_work();
        emit finished();
    }

signals:
    void finished();

private:
    std::function<void()> m_work;
};
