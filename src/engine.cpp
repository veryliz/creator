#include "engine.h"
#include "registration.h"
#include <Mlt.h>
#include <QPainter>
#include <QImageReader>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

void startMLT() {
    QDir app(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    // Windows MLT may derive its module path from the SDK layout, ignoring MLT_REPOSITORY.
    auto repo = app.absoluteFilePath("lib/mlt");
    if (QDir(repo).exists()) {
        qputenv("MLT_DATA", app.absoluteFilePath("share/mlt").toUtf8());
        // MLT's loader searches the module folder instead of the app folder, which holds the FFmpeg DLLs.
        SetDllDirectoryW(QDir::toNativeSeparators(app.absolutePath()).toStdWString().c_str());
    } else
        repo = qEnvironmentVariable("MLT_REPOSITORY");
    const auto path = repo.toUtf8();
    std::unique_ptr<Mlt::Repository> modules(Mlt::Factory::init(path.isEmpty() ? nullptr : path.constData()));
#else
    auto repo = app.absoluteFilePath("../PlugIns/mlt");
    if (QDir(repo).exists()) {
        qputenv("MLT_DATA", app.absoluteFilePath("../Resources/mlt").toUtf8());
        qputenv("MLT_REPOSITORY", repo.toUtf8());
    }
    std::unique_ptr<Mlt::Repository> modules(Mlt::Factory::init());
#endif
    mlt_log_set_level(MLT_LOG_ERROR);
}
void endMLT() { Mlt::Factory::close(); }
static void profileAt30(Mlt::Profile &p) {
    p.set_frame_rate(30, 1);
    p.set_progressive(1);
    p.set_width(1920);
    p.set_height(1080);
    p.set_sample_aspect(1, 1);
    p.set_display_aspect(16, 9);
    p.set_colorspace(709);
    p.set_explicit(1);
}
// Keep still formats used by older projects readable with a minimal Qt install.
static QImage readStill(const QString &path, Mlt::Profile &profile) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    auto image = reader.read();
    if (!image.isNull())
        return image;
    Mlt::Producer still(profile, "avformat", path.toUtf8().constData());
    require(still.is_valid(), "Unable to open still: " + path);
    std::unique_ptr<Mlt::Frame> frame(still.get_frame());
    require(frame && frame->is_valid(), "Unreadable image: " + path);
    int w = 0, h = 0;
    auto format = mlt_image_rgba;
    auto data = frame->get_image(format, w, h);
    require(data && format == mlt_image_rgba && w > 0 && h > 0 && !frame->get_int("test_image"),
            "Unreadable image: " + path);
    return QImage(data, w, h, w * 4, QImage::Format_RGBA8888).copy();
}
Layer Engine::importFile(const QString &file) {
    QFileInfo info(file);
    require(info.isFile(), "File not found.");
    Layer l{info.completeBaseName()};
    Clip c;
    c.file = info.canonicalFilePath();
    const QStringList stillTypes{"webp", "tiff", "tif", "jpg", "jpeg", "bmp", "png", "gif"};
    if (stillTypes.contains(info.suffix().toLower()) || QImageReader(c.file).canRead()) {
        Mlt::Profile profile;
        profileAt30(profile);
        require(!readStill(c.file, profile).isNull(), "Unreadable still image.");
        c.still = true;
        c.length = 90;
    } else {
        Mlt::Profile profile;
        profileAt30(profile);
        Mlt::Producer p(profile, "avformat", c.file.toUtf8().constData());
        require(p.is_valid(), "MLT could not open " + file);
        c.source = c.length = p.get_length();
        c.sound = p.get_int("audio_index") >= 0;
        if (p.get_int("video_index") < 0)
            l.kind = "audio";
        require(c.length > 0 && c.length <= limit && (l.video() || c.sound),
                "Unsupported media or duration.");
    }
    l.clips << c;
    return l;
}
struct Engine::Impl {
    Project project;
    Mlt::Profile profile;
    std::vector<std::unique_ptr<Mlt::Playlist>> lists;
    // Playlists contain unscaled source frames, even for shortened timeline pieces.
    QVector<QVector<int>> starts;
    QHash<QString, QImage> images;
    explicit Impl(const Project &p) : project(p) {
        project.validate();
        profileAt30(profile);
        for (const Layer &layer : p.tracks) {
            auto &list = lists.emplace_back(std::make_unique<Mlt::Playlist>(profile));
            auto &positions = starts.emplaceBack();
            if (!layer.enabled || layer.kind == "blur")
                continue;
            int end = 0, extra = 0;
            QHash<QString, std::shared_ptr<Mlt::Producer>> producers;
            for (const auto &c : layer.clips) {
                positions.append(c.at + extra);
                if (c.at > end)
                    list->blank(c.at - end - 1);
                if (c.still) {
                    if (!images.contains(c.file)) {
                        images[c.file] = readStill(c.file, profile);
                        require(!images[c.file].isNull(), "Unable to read " + c.file);
                    }
                    list->blank(c.length - 1);
                } else {
                    auto &reader = producers[c.file];
                    if (!reader) {
                        reader = std::make_shared<Mlt::Producer>(profile, "avformat",
                                                                 c.file.toUtf8().constData());
                        require(reader->is_valid(), "Unable to decode " + c.file);
                        reader->set("threads", 2);
                        if (!layer.video())
                            reader->set("video_index", -1);
                        Mlt::Filter convert(profile, "swresample");
                        require(convert.is_valid(), "Missing MLT swresample filter.");
                        reader->attach(convert);
                    }
                    int last = c.offset + (c.freeze ? 1 : c.sourceFrames()) - 1;
                    if (!c.freeze)
                        extra += c.sourceFrames() - c.length;
                    // The Python importer rounds a fractional last frame up. MLT rounds to nearest.
                    if (last == reader->get_length() && c.source == last + 1) {
                        reader->set("length", last + 1);
                        reader->set_in_and_out(0, last);
                    }
                    require(last < reader->get_length(), "Clip exceeds available media: " + c.file);
                    require(list->append(*reader, c.offset, last) == 0,
                            "Cannot append media to MLT playlist.");
                    if (c.freeze && c.length > 1)
                        list->blank(c.length - 2);
                }
                end = c.end();
            }
        }
    }
};
Engine::Engine(const Project &p) : d(std::make_unique<Impl>(p)) {}
Engine::~Engine() = default;

static QRect placed(QSize source, QRect area, bool fill = false) {
    QRect r(QPoint(),
            source.scaled(area.size(), fill ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio));
    r.moveCenter(area.center());
    return r;
}
static std::unique_ptr<Mlt::Frame> readFrame(Mlt::Playlist &list, int pos) {
    if (list.position() != pos)
        list.seek(pos);
    std::unique_ptr<Mlt::Frame> frame(list.get_frame());
    require(frame && frame->is_valid(), "MLT frame unavailable.");
    return frame;
}

// A 30 fps frame holds 1,600 stereo samples, or 16 per hundredth of a source frame.
// Average each output sample's source interval, including fractional edges. Stop
// at the exact cut and leave any unused fraction of the last output frame silent.
static void mixClip(std::array<int, 3200> &mix, Mlt::Playlist &list, Mlt::Frame &first, int pos,
                    const Clip &clip, int local, int volume) {
    const int start = (clip.phase + local * clip.speed) % 100 * 16;
    const int ticks = qMin(clip.speed, clip.sourceTicks() - local * clip.speed);
    const int end = start + ticks * 16;
    std::array<int, 3200> sum{};
    for (int base = 0; base < end; base += 1600) {
        auto next = base ? readFrame(list, pos + base / 1600) : nullptr;
        auto &frame = next ? *next : first;
        int rate = 48000, channels = 2, samples = 1600;
        auto format = mlt_audio_s16;
        auto data = static_cast<qint16 *>(frame.get_audio(format, rate, channels, samples));
        require(data && format == mlt_audio_s16 && rate == 48000 && channels == 2,
                "MLT could not convert the audio.");
        if (!clip.retimed()) {
            for (int i = 0; i < qMin(3200, samples * 2); ++i)
                mix[i] += data[i] * volume / 100;
            return;
        }
        for (int i = qMax(0, start - base); i < qMin(samples, qMin(1600, end - base)); ++i) {
            const int index = (base + i - start) * 100;
            const int dest = index / clip.speed;
            const int weight = qMin(100, clip.speed - index % clip.speed);
            for (int channel = 0; channel < 2; ++channel) {
                int sample = data[2 * i + channel];
                sum[2 * dest + channel] += weight * sample;
                if (weight < 100)
                    sum[2 * (dest + 1) + channel] += (100 - weight) * sample;
            }
        }
    }
    for (int i = 0; i < 3200; ++i)
        mix[i] += sum[i] / clip.speed * volume / 100;
}
Packet Engine::frame(int n, QSize target, bool sound, bool original) {
    const Project &p = d->project;
    Packet result;
    std::array<int, 3200> mix{};
    QImage canvasImage;
    if (!target.isEmpty()) {
        canvasImage = QImage(canvas.size(), QImage::Format_RGBA8888);
        canvasImage.fill(Qt::black);
    }
    for (int row = 0; row < p.tracks.size(); ++row) {
        auto &l = p.tracks[row];
        int idx = l.index(n);
        if (!l.enabled || idx < 0)
            continue;
        if (l.kind == "blur") {
            if (!canvasImage.isNull()) {
                int step = 2 + l.strength / 3;
                QImage small = canvasImage.copy(l.rect).scaled(
                    qMax(1, l.rect.width() / step), qMax(1, l.rect.height() / step), Qt::IgnoreAspectRatio,
                    Qt::SmoothTransformation);
                QPainter draw(&canvasImage);
                draw.setRenderHint(QPainter::SmoothPixmapTransform);
                draw.drawImage(l.rect, small);
            }
            continue;
        }
        auto &c = l.clips[idx];
        bool picture = !canvasImage.isNull() && l.video() && l.opacity;
        bool audible = sound && c.sound && !c.freeze && !c.still && l.volume;
        if (!picture && !audible)
            continue;
        const int local = n - c.at;
        const int pos = d->starts.at(row).at(idx) + (c.freeze ? 0 : (c.phase + local * c.speed) / 100);
        auto &list = *d->lists.at(row);
        auto frame = c.still ? nullptr : readFrame(list, pos);
        if (picture) {
            QImage image;
            if (c.still)
                image = d->images.value(c.file);
            else {
                int w = 0, h = 0;
                auto format = mlt_image_rgba;
                auto buf = frame->get_image(format, w, h);
                require(buf && format == mlt_image_rgba && w > 0 && h > 0 && !frame->get_int("test_image"),
                        "MLT failed to decode video: " + c.file);
                image = QImage(buf, w, h, w * 4, QImage::Format_RGBA8888);
            }
            QPainter draw(&canvasImage);
            draw.setRenderHint(QPainter::SmoothPixmapTransform);
            draw.setOpacity(l.opacity / 100.0);
            draw.drawImage(placed(image.size(), l.rect), image);
        }
        if (audible)
            mixClip(mix, list, *frame, pos, c, local, l.volume);
    }
    if (sound)
        for (size_t i = 0; i < mix.size(); ++i)
            result.pcm[i] = qBound(-32768, mix[i], 32767);
    if (original || target.isEmpty() || (target == canvas.size() && p.crop == canvas))
        result.image = canvasImage;
    else {
        result.image = QImage(target, QImage::Format_RGBA8888);
        require(!result.image.isNull(), "Output is too large for available memory.");
        result.image.fill(Qt::black);
        QPainter draw(&result.image);
        draw.setRenderHint(QPainter::SmoothPixmapTransform);
        draw.drawImage(placed(p.crop.size(), result.image.rect(), p.fit == "fill"), canvasImage, p.crop);
    }
    return result;
}

// Feed the same MLT composition as preview to FFmpeg. A bounded pipe keeps
// large projects out of command-line arguments and avoids holding frames in RAM.
void exportMovie(const Project &p, int a, int b, const QString &dest,
                 const std::function<bool(int)> &progress) {
    require(0 <= a && a < b && b <= p.length(), "Empty export interval.");
    require(allowed(b - a), QString("Register to export more than %1 seconds.").arg(freeExportSeconds));
    require(dest.endsWith(".mp4", Qt::CaseInsensitive), "Choose an MP4 file.");
    p.checkDestination(dest);
    Engine engine(p);
    auto tick = [&](int percent) { require(progress(percent), "Export cancelled."); };
    QTemporaryFile audio;
    require(audio.open(), "Cannot create temporary audio.");
    for (int i = a; i < b; ++i) {
        tick(15 * (i - a) / (b - a));
        auto samples = engine.frame(i, {}, true).pcm;
        require(audio.write(reinterpret_cast<const char *>(samples.data()), sizeof(samples)) ==
                    sizeof(samples),
                "Error writing temporary audio.");
    }
    require(audio.flush(), "Unable to write the audio mix.");
    audio.close();
    QTemporaryFile video(QFileInfo(dest).absolutePath() + "/.status402-XXXXXX");
    require(video.open(), "Cannot write to destination.");
    video.close();
    QString binary = QCoreApplication::applicationDirPath() + "/ffmpeg";
#ifdef Q_OS_WIN
    binary += ".exe";
#endif
    if (!QFileInfo::exists(binary))
        binary = QStandardPaths::findExecutable("ffmpeg");
    require(!binary.isEmpty(), "FFmpeg was not found.");
    QProcess encoder;
    encoder.start(binary, {"-v",
                           "error",
                           "-nostdin",
                           "-y",
                           "-f",
                           "rawvideo",
                           "-pix_fmt",
                           "rgba",
                           "-s",
                           QString("%1x%2").arg(p.size.width()).arg(p.size.height()),
                           "-r",
                           "30",
                           "-i",
                           "pipe:0",
                           "-f",
                           "s16le",
                           "-ar",
                           "48000",
                           "-ac",
                           "2",
                           "-i",
                           audio.fileName(),
                           "-c:v",
                           "libx264",
                           "-pix_fmt",
                           "yuv420p",
                           "-preset",
                           "veryfast",
                           "-crf",
                           "18",
                           "-c:a",
                           "aac",
                           "-b:a",
                           "192k",
                           "-movflags",
                           "+faststart",
                           "-f",
                           "mp4",
                           video.fileName()});
    require(encoder.waitForStarted(), "Could not start the FFmpeg encoder.");
    try {
        for (int i = a; i < b; ++i) {
            tick(15 + 83 * (i - a) / (b - a));
            QImage pic = engine.frame(i, p.size, false).image;
            auto bytes = pic.sizeInBytes();
            require(encoder.write(reinterpret_cast<const char *>(pic.constBits()), bytes) == bytes,
                    "Encoder stopped.");
            while (encoder.bytesToWrite() > bytes)
                require(encoder.waitForBytesWritten(30000), "Encoder stalled.");
        }
        encoder.closeWriteChannel();
        bool done = encoder.waitForFinished(120000);
        require(done && encoder.exitStatus() == QProcess::NormalExit && encoder.exitCode() == 0,
                "Encoding failed. " + QString::fromUtf8(encoder.readAllStandardError()).right(500));
    } catch (...) {
        encoder.kill();
        encoder.waitForFinished();
        throw;
    }
    tick(99);
    Mlt::Profile profile;
    profileAt30(profile);
    Mlt::Producer check(profile, "avformat", video.fileName().toUtf8().constData());
    require(check.is_valid() && check.get_int("video_index") >= 0 && check.get_int("audio_index") >= 0 &&
                check.get_length() == b - a && check.get_int("width") == p.size.width() &&
                check.get_int("height") == p.size.height(),
            "Export verification failed. Check frame count, dimensions and audio.");
    QSaveFile output(dest);
    require(output.open(QFile::WriteOnly) && video.open(), "Unable to publish the exported movie.");
    while (!video.atEnd()) {
        tick(99);
        auto block = video.read(1024 * 1024);
        require(!block.isEmpty() && output.write(block) == block.size(), "Cannot copy exported movie.");
    }
    tick(99);
    require(output.commit(), "Cannot finalize output file.");
}
