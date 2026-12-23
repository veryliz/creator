#pragma once
#include "project.h"
#include <QImage>
#include <array>

struct Packet {
    QImage image;
    std::array<qint16, 3200> pcm{};
};
struct Engine {
    struct Impl;
    std::unique_ptr<Impl> d;
    explicit Engine(const Project &project);
    ~Engine();
    static Layer importFile(const QString &file);
    Packet frame(int frame, QSize target, bool sound, bool original = false);
};
void exportMovie(const Project &project, int a, int b, const QString &dest,
                 const std::function<bool(int)> &progress);
void startMLT();
void endMLT();
