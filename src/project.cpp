#include "project.h"

std::optional<Clip> Clip::part(int a, int b, int dest) const {
    int lo = qMax(at, a), hi = qMin(end(), b);
    if (lo >= hi)
        return {};
    Clip c = *this;
    if (canSpeed()) {
        int start = phase + (lo - at) * speed;
        c.offset += start / 100;
        c.phase = start % 100;
        if (hi < end())
            c.tail = 0;
    }
    c.at = dest + lo - a;
    c.length = hi - lo;
    return c;
}
int Layer::index(int f) const {
    auto i = std::upper_bound(clips.begin(), clips.end(), f, [](int n, const Clip &c) { return n < c.at; });
    return (i == clips.begin() || (i - 1)->end() <= f) ? -1 : int(i - clips.begin() - 1);
}
bool Layer::intersects(int a, int b) const {
    return std::any_of(clips.cbegin(), clips.cend(),
                       [=](const Clip &c) { return c.at < b && c.end() > a; });
}
int Layer::moveStart(int i, int frame, int boundary, bool drag) {
    editable();
    require(i >= 0 && i < clips.size(), "Select a clip.");
    const int first = i ? clips.at(i - 1).end() : 0;
    const int last = boundary - (end() - clips.at(i).at);
    require(first <= last, "The clips do not fit within the timeline.");
    if (drag)
        frame = qBound(first, frame, last);
    require(frame >= first, "The clip cannot overlap the previous clip.");
    require(frame <= last, "The last clip would exceed the timeline.");
    const int delta = frame - clips.at(i).at;
    for (int j = i; j < clips.size(); ++j)
        clips[j].at += delta;
    return frame;
}
void Layer::retime(int i, int at, int offset, int duration) {
    editable();
    require(i >= 0 && i < clips.size(), "Select a clip.");
    require(duration >= 1 && duration <= limit && at >= 0 && at <= limit - duration && offset >= 0 &&
                offset <= limit,
            "The clip must fit within the timeline.");
    Layer candidate = *this;
    auto &c = candidate.clips[i];
    if (duration != c.length)
        c.tail = 0;
    c.length = duration;
    if (c.canSpeed()) {
        if (offset != c.offset)
            c.phase = 0;
        require(offset + c.sourceFrames() <= c.source, "Source start and duration exceed the available frames.");
        c.offset = offset;
    }
    require(i + 1 == clips.size() || c.end() <= clips.at(i + 1).at,
            "The new duration would overlap the next clip.");
    candidate.moveStart(i, at);
    clips = std::move(candidate.clips);
}
void Layer::setSpeed(int i, int percent) {
    editable();
    require(i >= 0 && i < clips.size() && clips.at(i).canSpeed(), "Select a movie or audio clip.");
    require(percent >= 100 && percent <= 800, "Choose a speed from 1× to 8×.");
    const int ticks = clips.at(i).sourceTicks();
    const int length = (ticks + percent - 1) / percent;
    const int shift = length - clips.at(i).length;
    require(end() + shift <= limit, "The slower clip would exceed the timeline limit.");
    auto &clip = clips[i];
    clip.speed = percent;
    clip.length = length;
    clip.tail = length * percent - ticks;
    // Ripple just this track, retaining the gaps between its clips.
    for (int j = i + 1; j < clips.size(); ++j)
        clips[j].at += shift;
}
void Layer::split(int f) {
    editable();
    int i = index(f);
    require(i >= 0 && clips.at(i).at != f, "Place the playhead inside a clip.");
    Clip c = clips[i];
    clips[i] = *c.part(c.at, f, c.at);
    clips.insert(i + 1, *c.part(f, c.end(), f));
}
void Layer::edit(QString action, int a, int b) {
    editable();
    require(0 <= a && a < b && b <= limit, "Select frames first.");
    QVector<Clip> out;
    auto copy = [&](int lo, int hi, int dest, bool freeze = false) {
        for (auto &c : std::as_const(clips))
            if (auto p = c.part(lo, hi, dest)) {
                if (freeze && kind != "blur") {
                    p->freeze = true;
                    p->speed = 100;
                    p->phase = p->tail = 0;
                }
                out.append(*p);
            }
    };
    if (action == "delete") {
        copy(0, a, 0);
        copy(b, limit, b);
    } else if (action == "keep")
        copy(a, b, 0);
    else if (action == "duplicate") {
        copy(0, b, 0);
        copy(a, b, b, b - a == 1);
        copy(b, limit, b + b - a);
    } else
        throw std::runtime_error("Unknown edit.");
    clips = out;
}
void Layer::insertClip(Clip c) {
    editable();
    require(c.at >= 0 && c.at <= limit - c.length, "Outside the timeline.");
    auto i =
        std::lower_bound(clips.begin(), clips.end(), c.at, [](const Clip &x, int f) { return x.at < f; });
    require((i == clips.begin() || (i - 1)->end() <= c.at) && (i == clips.end() || c.end() <= i->at),
            "Clips cannot overlap on one track.");
    clips.insert(i, c);
}
void Layer::mask(int a, int b, bool visible) {
    require(kind == "blur", "Select a blur layer.");
    edit("delete", a, b);
    if (visible) {
        insertClip(Clip{a, b - a});
        QVector<Clip> combined;
        for (const auto &c : std::as_const(clips)) {
            if (!combined.isEmpty() && combined.last().end() == c.at)
                combined.last().length += c.length;
            else
                combined << c;
        }
        clips = std::move(combined);
    }
}
int Project::length() const {
    int n = 0;
    for (auto &l : tracks)
        if (l.kind != "blur")
            n = qMax(n, l.end());
    return n;
}
QString Project::uniqueName(QString base) const {
    QString name = base;
    int number = 2;
    while (std::any_of(tracks.cbegin(), tracks.cend(), [&](const Layer &l) { return l.name == name; }))
        name = base + " (" + QString::number(number++) + ")";
    return name;
}
void Project::edit(QString action, int a, int b, int row, bool allUnlocked) {
    require(0 <= a && a < b && b <= length(), "Select frames on the timeline.");
    if (!allUnlocked) {
        require(row >= 0 && row < tracks.size(), "Select a track.");
        tracks.at(row).editable();
    }
    bool match = false;
    for (int i = 0; i < tracks.size(); ++i) {
        auto &l = tracks.at(i);
        if ((allUnlocked ? !l.locked : i == row) && l.intersects(a, b))
            match = true;
    }
    require(match, "The selection contains no editable clips.");
    for (int i = 0; i < tracks.size(); ++i) {
        auto &l = tracks[i];
        if (allUnlocked ? !l.locked : i == row)
            l.edit(action, a, b);
    }
}
int Project::move(int row, int clip, int dest, int f, bool drag, bool single) {
    require(row >= 0 && dest >= 0 && row < tracks.size() && dest < tracks.size() && clip >= 0 &&
                clip < tracks.at(row).clips.size(),
            "Select a clip.");
    auto &from = tracks[row];
    auto &to = tracks[dest];
    from.editable();
    to.editable();
    require(row == dest || (from.video() && to.video()) || (from.kind == "audio" && to.kind == "audio"),
            "Choose a matching track.");
    const int boundary = from.kind == "blur" ? length() : limit;
    if (row == dest && !single)
        return from.moveStart(clip, f, boundary, drag);
    Clip c = from.clips.at(clip);
    int maximum = boundary - c.length;
    if (drag && maximum >= 0)
        f = qBound(0, f, maximum);
    require(f >= 0 && f <= maximum, "Move the clip within the timeline.");
    if (drag && row == dest && f != c.at) {
        int direction = f > c.at ? 1 : -1, remaining = qAbs(f - c.at);
        // Shift-drag reorders touching pieces. A gap ends the run.
        auto run = from.clips;
        run.removeAt(clip);
        bool overlap = std::any_of(run.cbegin(), run.cend(),
                                   [&](const Clip &x) { return x.at < f + c.length && x.end() > f; });
        if (overlap) {
            for (int i = clip + direction; i >= 0 && i < from.clips.size(); i += direction) {
                auto &neighbor = from.clips[i];
                int gap = direction > 0 ? neighbor.at - c.end() : c.at - neighbor.end();
                if (gap > 0 || remaining * 2 < neighbor.length) {
                    c.at += direction * qMin(remaining, qMax(gap, 0));
                    break;
                }
                neighbor.at -= direction * c.length;
                c.at += direction * neighbor.length;
                remaining = qMax(0, remaining - neighbor.length);
            }
            from.clips.removeAt(clip);
            from.insertClip(c);
            return c.at;
        }
    }
    c.at = f;
    Layer candidate = to;
    if (row == dest)
        candidate.clips.removeAt(clip);
    candidate.insertClip(c);
    if (row != dest)
        from.clips.removeAt(clip);
    to = candidate;
    return f;
}
void Project::detach(int row, int clip) {
    auto &l = tracks[row];
    l.editable();
    require(l.video(), "Select a video track.");
    Layer out{uniqueName("Audio · " + l.name), "audio"};
    out.volume = l.volume;
    out.enabled = l.enabled;
    for (int i = 0; i < l.clips.size(); ++i) {
        auto &c = l.clips[i];
        if ((clip < 0 || i == clip) && c.sound && !c.freeze && !c.still) {
            out.clips << c;
            c.sound = false;
        }
    }
    require(!out.clips.empty(), "No attached audio here.");
    tracks << out;
}
void Project::validate() const {
    auto validRect = [](QRect r) { return r.width() >= 2 && r.height() >= 2 && canvas.contains(r); };
    require(validRect(crop) && (fit == "fill" || fit == "fit"), "Invalid output framing.");
    for (int n : {size.width(), size.height()})
        require(n >= 2 && n <= 8192 && !(n % 2), "Output dimensions must be even, from 2 to 8192.");
    bool hasMain = false;
    for (auto &l : tracks) {
        if (l.kind == "main") {
            require(!hasMain, "Multiple main layers.");
            hasMain = true;
        }
        require(l.video() || l.kind == "audio" || l.kind == "blur", "Invalid layer type.");
        require(validRect(l.rect) && l.volume >= 0 && l.volume <= 200 && l.opacity >= 0 &&
                    l.opacity <= 100 && l.strength >= 1 && l.strength <= 100,
                "Invalid layer settings.");
        int end = 0;
        for (auto &c : l.clips) {
            require(c.at >= end && c.length >= 1 && c.length <= limit && c.at <= limit - c.length &&
                        c.offset >= 0 && c.offset <= limit && c.source >= 0 && c.source <= limit,
                    "Invalid or overlapping clips.");
            require((l.kind == "blur") == c.file.isEmpty(), "Invalid source.");
            if (c.retimed())
                require(c.canSpeed() && c.speed >= 100 && c.speed <= 800 && c.phase >= 0 &&
                            c.phase < 100 && c.tail >= 0 && c.tail < c.speed &&
                            c.offset + c.sourceFrames() <= c.source,
                        "Invalid clip speed or source range.");
            end = c.end();
        }
        for (auto it = l.marks.begin(); it != l.marks.end(); ++it)
            require(it.key() >= 0 && it.key() < limit && !it.value().trimmed().isEmpty(),
                    "Invalid bookmark.");
    }
}
void Project::checkDestination(const QString &file) const {
    QFileInfo dst(file);
    for (auto &l : tracks)
        for (auto &c : l.clips)
            if (!c.file.isEmpty())
                require(dst != QFileInfo(c.file),
                        "Choose a different destination to preserve source media.");
}
static QJsonArray rectJson(QRect r) { return {r.x(), r.y(), r.width(), r.height()}; }
static QRect readRect(QJsonValue v) {
    auto a = v.toArray();
    require(a.size() == 4, "Missing rectangle.");
    for (auto x : a)
        require(x.toInt(-1) >= 0 && x.toInt() <= 1920, "Invalid rectangle.");
    return {a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt()};
}
void Project::save(const QString &file) const {
    validate();
    checkDestination(file);
    QDir folder(QFileInfo(file).absoluteDir().canonicalPath());
    QJsonArray layers;
    int version = 1;
    for (auto &l : tracks) {
        QJsonArray clips, marks;
        for (auto &c : l.clips) {
            QJsonObject item{{"at", c.at}, {"length", c.length}, {"offset", c.offset},
                             {"source_frames", c.source},
                             {"path", c.file.isEmpty() ? QString("") : folder.relativeFilePath(c.file)},
                             {"audio", c.sound}, {"still", c.still}, {"freeze", c.freeze}};
            if (c.retimed()) {
                version = 2;
                item["speed_percent"] = c.speed;
                item["source_phase"] = c.phase;
                item["end_trim"] = c.tail;
            }
            clips.append(item);
        }
        for (auto i = l.marks.begin(); i != l.marks.end(); ++i)
            marks.append(QJsonObject{{"frame", i.key()}, {"name", i.value()}});
        layers.append(QJsonObject{{"kind", l.kind},
                                  {"name", l.name},
                                  {"clips", clips},
                                  {"rect", rectJson(l.rect)},
                                  {"locked", l.locked},
                                  {"enabled", l.enabled},
                                  {"volume", l.volume},
                                  {"opacity", l.opacity},
                                  {"strength", l.strength},
                                  {"bookmarks", marks}});
    }
    auto bytes = QJsonDocument(QJsonObject{{"version", version},
                                           {"fps", fps},
                                           {"layers", layers},
                                           {"crop", rectJson(crop)},
                                           {"width", size.width()},
                                           {"height", size.height()},
                                           {"fit", fit}})
                     .toJson();
    QSaveFile f(file);
    require(f.open(QFile::WriteOnly) && f.write(bytes) == bytes.size() && f.commit(), f.errorString());
}
Project Project::load(const QString &file) {
    QFile f(file);
    require(f.open(QFile::ReadOnly) && f.size() < 32 * 1024 * 1024, "Cannot read this project.");
    auto json = QJsonDocument::fromJson(f.readAll()).object();
    int version = json["version"].toInt();
    require((version == 1 || version == 2) && json["fps"].toInt() == fps && json["layers"].isArray(),
            "Expected a 30 fps .cutfield project.");
    Project p;
    p.size = {json["width"].toInt(), json["height"].toInt()};
    p.crop = readRect(json["crop"]);
    p.fit = json["fit"].toString();
    QDir base(QFileInfo(file).absoluteDir().canonicalPath());
    for (auto value : json["layers"].toArray()) {
        auto v = value.toObject();
        Layer l{v["name"].toString(), v["kind"].toString()};
        l.rect = readRect(v["rect"]);
        l.enabled = v["enabled"].toBool(true);
        l.locked = v["locked"].toBool();
        l.volume = v["volume"].toInt(100);
        l.opacity = v["opacity"].toInt(100);
        l.strength = v["strength"].toInt(55);
        for (auto mark : v["bookmarks"].toArray()) {
            auto m = mark.toObject();
            l.marks[m["frame"].toInt(-1)] = m["name"].toString();
        }
        require(v["clips"].isArray(), "Missing clip list.");
        for (auto item : v["clips"].toArray()) {
            auto o = item.toObject();
            QString path = o["path"].toString();
            if (!path.isEmpty()) {
                path = QFileInfo(base.absoluteFilePath(path)).canonicalFilePath();
                require(QFileInfo(path).isFile(), "Missing media: " + o["path"].toString());
            }
            l.clips.append(Clip{o["at"].toInt(-1), o["length"].toInt(), o["offset"].toInt(),
                                o["source_frames"].toInt(), path, o["audio"].toBool(), o["still"].toBool(),
                                o["freeze"].toBool()});
            if (version == 2 && o.contains("speed_percent")) {
                auto &clip = l.clips.last();
                clip.speed = o["speed_percent"].toInt(-1);
                clip.phase = o["source_phase"].toInt(-1);
                clip.tail = o["end_trim"].toInt(-1);
            }
        }
        if (l.kind == "main" && l.name == "Main" && l.clips.isEmpty() && l.marks.isEmpty() && l.enabled &&
            !l.locked && l.rect == canvas && l.volume == 100 && l.opacity == 100 && l.strength == 55)
            continue;
        p.tracks.append(l);
    }
    p.validate();
    return p;
}
