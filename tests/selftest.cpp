#include "editor.h"
#include "registration.h"
#include <iostream>
#include <SDL.h>

void modelChecks();
void interactionChecks(Editor &, const Project &, const QStringList &);
void renderChecks(const Project &, QTemporaryDir &);
static void waitOn(std::function<bool()> ready) {
    QDeadlineTimer deadline(20000);
    while (!ready() && !deadline.hasExpired()) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    require(ready(), "Preview timeout.");
}
int selfTest(const QStringList &args) {
    QTemporaryDir temp;
    require(temp.isValid(), "Test directory unavailable.");
    modelChecks();
    Layer v{"Test"};
    v.clips = {{0, 100, 0, 100, "clip.mp4", true}};
    v.split(40);
    require(v.clips.size() == 2 && v.clips[1].offset == 40, "Split failed.");
    v.edit("delete", 35, 55);
    require(v.index(38) < 0 && v.clips[1].at == 55 && v.clips[1].offset == 55, "Delete filled gap.");
    Project p;
    p.tracks = {v, Layer{"Second"}};
    p.move(0, 1, 1, 68);
    p.detach(1);
    require(p.tracks.size() == 3 && p.tracks[2].clips.first().sound && !p.tracks[1].clips.first().sound,
            "Audio detach failed.");
    p.tracks[0].locked = true;
    try {
        p.tracks[0].split(10);
        return 1;
    } catch (const std::exception &) {
    }
    Layer blur{"Blur", "blur"};
    blur.mask(0, 120, true);
    blur.mask(30, 80, false);
    require(blur.index(40) < 0 && blur.index(80) >= 0, "Timed blur failed.");
    const bool registered = !registeredEmail().isEmpty();
    require(!allowed(0) && allowed(1) && allowed(301) && allowed(900) && allowed(901) == registered,
            "Export rules failed.");
    std::cout << "PASS edits, locks, gaps, moves, audio detach, timed masks, 900/901 frame policy. "
                 "Registration present: "
              << registered << std::endl;
    int i = args.indexOf("--project");
    if (i < 0)
        return 0;
    require(i + 1 < args.size(), "Specify a project.");
    p = Project::load(args[i + 1]);
    require(p.length() >= 301, "Integration fixture needs at least 301 frames.");
    p.tracks[0].marks[13] = "Intro";
    auto file = temp.filePath("Alpine journal.cutfield");
    p.save(file);
    auto roundtrip = Project::load(file);
    require(roundtrip.length() == p.length() && roundtrip.tracks[0].marks.value(13) == "Intro",
            "Round trip failed.");
    Editor editor;
    editor.show();
    if (args.contains("--snapshot") && !QFile::exists("native-empty.png"))
        editor.grab().save("native-empty.png");
    editor.load(file);
    waitOn([&] { return !editor.pending; });
    require(!editor.monitor->image.isNull(), "No preview.");
    editor.seek(82);
    editor.seek(150);
    editor.seek(85);
    waitOn([&] { return !editor.pending; });
    require(editor.pos == 85 && !editor.monitor->image.isNull(), "Seek failed.");
    if (args.contains("--snapshot") && !QFile::exists("native-window.png"))
        editor.grab().save("native-window.png");
    if (args.contains("--fixture")) {
        editor.monitor->setZoom(2.0, editor.monitor->rect().center());
        waitOn([&] { return !editor.pending; });
        require(editor.monitor->image.size() == canvas.size(), "Magnified preview lost detail.");
        if (args.contains("--snapshot") && !QFile::exists("native-zoom.png"))
            editor.grab().save("native-zoom.png");
        editor.zoomFit->click();
        waitOn([&] { return !editor.pending; });
    }
    // Drag across row boundaries, keeping the initial row active.
    auto timeline = editor.timeline;
    auto drag = [&](QEvent::Type type, int frame, int row) {
        QPointF point(timeline->xFor(frame) + 1, timeline->yFor(row) + 18);
        QMouseEvent event(type, point, point, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(timeline, &event);
    };
    drag(QEvent::MouseButtonPress, 25, 0);
    drag(QEvent::MouseMove, 42, 1);
    drag(QEvent::MouseButtonRelease, 42, 1);
    require(editor.active == 0 && editor.a == 25 && editor.b == 43, "Track selection failed.");
    editor.edit("delete");
    require(editor.project.tracks[0].index(30) < 0 && editor.project.tracks[0].index(43) >= 0,
            "UI delete failed.");
    editor.undo();
    editor.seek(85);
    waitOn([&] { return !editor.pending; });
    editor.togglePlay();
    waitOn([&] { return editor.pos >= 96 || !editor.playing; });
    require(editor.pos >= 96, "Playback failed.");
    editor.stop();
    editor.seek(editor.project.length() - 4);
    editor.togglePlay();
    waitOn([&] { return !editor.playing; });
    require(editor.pos == editor.project.length() - 1 && editor.buffered.isEmpty(),
            "End of playback failed.");
    std::cout << "PASS project round trip, preview, seeks, playback. Audio device: " << bool(editor.device)
              << std::endl;
    editor.seek(96);
    editor.edit("split");
    require(editor.project.tracks.first().clips.size() > p.tracks.first().clips.size(),
            "Editor split failed.");
    editor.undo();
    if (args.contains("--fixture")) {
        editor.seek(30);
        editor.edit("split");
        editor.seek(150);
        editor.edit("split");
        editor.changeSpeed(1, 200);
        waitOn([&] { return !editor.pending; });
        require(editor.pos == 30 && editor.a == 30 && editor.b == 90, "Fast clip selection failed.");
        if (args.contains("--snapshot") && !QFile::exists("native-speed.png"))
            editor.grab().save("native-speed.png");
        editor.togglePlay();
        waitOn([&] { return editor.pos >= 36 || !editor.playing; });
        require(editor.pos >= 36, "Fast clip playback failed.");
        editor.stop();
        editor.undo();
        editor.undo();
        editor.undo();
        interactionChecks(editor, p, args);
        renderChecks(p, temp);
    }
    p.size = {640, 360};
    Engine engine(p);
    auto f = engine.frame(90, p.size, true);
    require(!f.image.isNull() && *std::max_element(f.pcm.begin(), f.pcm.end()) > 0, "No audio or picture.");
    auto shortFilm = p;
    for (auto &track : shortFilm.tracks)
        track.edit("keep", 0, 30);
    shortFilm.crop = QRect(100, 80, 1000, 600);
    shortFilm.size = {320, 240};
    exportMovie(shortFilm, 0, 30, temp.filePath("one-second.mp4"), [](int) { return true; });
    require(Engine::importFile(temp.filePath("one-second.mp4")).end() == 30, "Short crop failed.");
    QString out = temp.filePath("movie.mp4");
    if (args.contains("--save-test")) {
        out = QDir::current().filePath("native-test-output.mp4");
        require(!QFile::exists(out), "Test destination already exists.");
    }
    // Repeat the short fixture in memory to test a 30-second selection inside a longer edit.
    auto extended = p;
    for (int offset = p.length(); offset < 902; offset += p.length()) {
        for (int row = 0; row < p.tracks.size(); ++row) {
            for (auto clip : p.tracks.at(row).clips) {
                clip.at += offset;
                extended.tracks[row].clips.append(clip);
            }
        }
    }
    exportMovie(extended, 2, 902, out, [](int) { return true; });
    require(Engine::importFile(out).end() == 900, "30-second movie failed.");
    if (!registered) {
        try {
            exportMovie(extended, 0, 901, temp.filePath("blocked.mp4"), [](int) { return true; });
            return 1;
        } catch (const std::exception &err) {
            require(QString(err.what()).contains("Register"), "Wrong export error.");
        }
    } else
        exportMovie(extended, 0, 901, temp.filePath("registered.mp4"), [](int) { return true; });
    std::cout << "PASS MLT decode and 30-second export with audio, longer-export policy." << std::endl;
    return 0;
}
