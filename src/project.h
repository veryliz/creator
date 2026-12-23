#pragma once
#include <QtCore>
#include <optional>
#include <stdexcept>

constexpr int fps = 30, limit = 24 * 3600 * fps;
const QRect canvas(0, 0, 1920, 1080);
inline void require(bool ok, const QString &message) {
    if (!ok)
        throw std::runtime_error(message.toStdString());
}
struct Clip {
    int at = 0, length = 0, offset = 0, source = 0;
    QString file;
    bool sound = false, still = false, freeze = false;
    // Hundredths of a source frame. Preserve exact cut points across fractional speeds.
    int speed = 100, phase = 0, tail = 0;
    int end() const { return at + length; }
    bool canSpeed() const { return !still && !freeze && !file.isEmpty(); }
    bool retimed() const { return speed != 100 || phase || tail; }
    int sourceTicks() const { return length * speed - tail; }
    int sourceFrames() const { return (phase + sourceTicks() + 99) / 100; }
    QString speedLabel() const { return QString::number(speed / 100.0) + "×"; }
    std::optional<Clip> part(int a, int b, int dest) const;
};
struct Layer {
    QString name, kind = "video";
    QVector<Clip> clips;
    QRect rect = canvas;
    bool enabled = true, locked = false;
    int volume = 100, opacity = 100, strength = 55;
    QMap<int, QString> marks;
    bool video() const { return kind == "video" || kind == "main"; }
    int index(int f) const;
    int end() const { return clips.empty() ? 0 : clips.last().end(); }
    void editable() const { require(!locked, "Unlock this track first."); }
    bool intersects(int a, int b) const;
    int moveStart(int index, int frame, int boundary = limit, bool drag = false);
    void retime(int index, int at, int offset, int duration);
    void setSpeed(int index, int percent);
    void split(int frame);
    void edit(QString action, int a, int b);
    void insertClip(Clip c);
    void mask(int a, int b, bool visible);
};
struct Project {
    QVector<Layer> tracks;
    QSize size{1920, 1080};
    QRect crop = canvas;
    QString fit = "fit";
    int length() const;
    void edit(QString action, int a, int b, int row, bool allUnlocked);
    QString uniqueName(QString base) const;
    int move(int row, int clip, int dest, int frame, bool drag = false, bool single = false);
    void detach(int row, int clip = -1);
    void validate() const;
    void checkDestination(const QString &file) const;
    void save(const QString &file) const;
    static Project load(const QString &file);
};
