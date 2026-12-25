// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QString>

// Pictures are decoded by a helper process, which is this program again. It gets an open file and gives back the points of the
// picture. When it dies of a picture, or takes too long, the next one gets a new helper.
class Decoder
{
public:
    static constexpr qint64 Most = 32 << 20; // bytes of a file
    static int main(); // the helper; its side of the socket is 3
    ~Decoder();
    // It waits, so not in the thread of the window. The picture fills the size, and what stands out is cut off.
    QImage read(const QString &path, const QSize &size);
    int patience = 10'000; // ms
    int pid() const { return m_pid; }

private:
    bool start();
    void stop();
    int m_socket = -1, m_pid = 0;
};
