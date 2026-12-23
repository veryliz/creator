#include "editor.h"
#include <cmath>

Monitor::Monitor(Editor *editor) : e(editor) {
    setMinimumSize(300, 165);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}
// Keep the center in image coordinates so resizing the window preserves the view.
static int viewOffset(int viewport, int extent, double center) {
    if (extent <= viewport)
        return (viewport - extent) / 2;
    return qBound(viewport - extent, qRound(viewport * 0.5 - center * extent), 0);
}
QRect Monitor::area() const {
    auto source = tool.isEmpty() ? e->project.size : canvas.size();
    auto extent = (source.scaled(size(), Qt::KeepAspectRatio) * zoom).expandedTo({1, 1});
    return QRect(QPoint(viewOffset(width(), extent.width(), center.x()),
                        viewOffset(height(), extent.height(), center.y())), extent);
}
void Monitor::setOrigin(QPointF origin, QSize extent) {
    auto axis = [](int viewport, int length, double start) {
        if (length <= viewport)
            return 0.5;
        return (viewport * 0.5 - qBound(double(viewport - length), start, 0.0)) / length;
    };
    center = {axis(width(), extent.width(), origin.x()), axis(height(), extent.height(), origin.y())};
    update();
}
void Monitor::setZoom(double value, QPointF pivot) {
    if (!e->project.length() || !drag.isNull() || panButton != Qt::NoButton)
        return;
    value = qBound(minZoom, value, maxZoom);
    if (qFuzzyCompare(value, 1.0))
        value = 1.0;
    if (value == zoom)
        return;
    const auto before = area();
    const bool detailChanged = (zoom > 1.0) != (value > 1.0);
    zoom = value;
    const auto extent = area().size();
    if (!before.contains(pivot.toPoint()))
        pivot = QPointF(width() * 0.5, height() * 0.5);
    const auto offset = pivot - before.topLeft();
    setOrigin(pivot - QPointF(offset.x() * extent.width() / before.width(),
                              offset.y() * extent.height() / before.height()), extent);
    updateCursor();
    e->updateZoomControls();
    if (detailChanged && !e->playing && tool.isEmpty())
        e->preview();
}
void Monitor::updateCursor() {
    if (panButton != Qt::NoButton)
        setCursor(Qt::ClosedHandCursor);
    else if (!tool.isEmpty())
        setCursor(Qt::CrossCursor);
    else if (zoom > 1.0)
        setCursor(Qt::OpenHandCursor);
    else
        unsetCursor();
}
bool Monitor::event(QEvent *ev) {
    if (ev->type() == QEvent::NativeGesture) {
        auto gesture = static_cast<QNativeGestureEvent *>(ev);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            setZoom(zoom * (1.0 + gesture->value()), gesture->position());
            return true;
        }
    }
    return QWidget::event(ev);
}
void Monitor::wheelEvent(QWheelEvent *ev) {
    const double steps = ev->pixelDelta().isNull() ? ev->angleDelta().y() / 120.0
                                                   : ev->pixelDelta().y() / 100.0;
    setZoom(zoom * std::pow(1.25, steps), ev->position());
    ev->accept();
}
void Monitor::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), QColor("#0a0d13"));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!image.isNull())
        p.drawImage(area(), image);
    else {
        if (!e->project.length()) {
            auto center = rect().center() - QPoint(0, 50);
            p.save();
            p.translate(center);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor("#69aaf6"), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawRoundedRect(QRectF(-20, -14, 40, 28), 4, 4);
            p.drawPolygon(QPolygonF{{-4, -6}, {6, 0}, {-4, 6}});
            for (int x : {-15, 15})
                for (int y : {-8, 0, 8})
                    p.drawPoint(x, y);
            p.restore();
        }
        p.setPen(QColor("#d5dfef"));
        p.setFont(QFont("Arial", 18, QFont::DemiBold));
        p.drawText(rect().translated(0, 0), Qt::AlignCenter,
                   e->project.length() ? "Preparing preview…" : "Drop media here");
        if (!e->project.length()) {
            p.setPen(QColor("#8493ae"));
            p.setFont(QFont("Arial", 13));
            p.drawText(rect().translated(0, 29), Qt::AlignCenter, "Click to import video, audio or images");
        }
    }
    if (tool == "layer" && e->layer() && drag.isNull()) {
        QRect box = overlayRect();
        p.setPen(QPen(QColor("#8ad4ff"), 2, Qt::DashLine));
        p.drawRect(box.adjusted(1, 1, -1, -1));
        for (auto point : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()})
            p.fillRect(QRect(point - QPoint(4, 4), QSize(9, 9)), QColor("#a4dbff"));
    }
    if (!tool.isEmpty()) {
        p.setPen(QPen(QColor("#61beff"), 2));
        p.drawRect(area().adjusted(1, 1, -1, -1));
        if (!drag.isNull()) {
            p.fillRect(drag, QColor(72, 158, 250, 50));
            p.drawRect(drag);
        }
        QString instruction =
            tool == "layer"
                ? "Drag to move  ·  Drag corners to resize  ·  Shift to redraw  ·  Esc to cancel"
                : "Draw " + tool + " area    ·    Esc to cancel";
        p.fillRect(10, 10, p.fontMetrics().horizontalAdvance(instruction) + 20, 28,
                   QColor(13, 23, 39, 230));
        p.drawText(20, 29, instruction);
    }
}
QRect Monitor::overlayRect() const {
    auto l = e->layer();
    if (!l)
        return {};
    auto view = area();
    double sx = view.width() / 1920., sy = view.height() / 1080.;
    return QRect(view.topLeft() + QPoint(qRound(l->rect.x() * sx), qRound(l->rect.y() * sy)),
                 QSize(qRound(l->rect.width() * sx), qRound(l->rect.height() * sy)));
}
void Monitor::mousePressEvent(QMouseEvent *ev) {
    if (panButton != Qt::NoButton || !drag.isNull())
        return;
    if (!e->project.length()) {
        if (ev->button() == Qt::LeftButton)
            e->browse();
        return;
    }
    const bool pan = tool.isEmpty() || ev->modifiers().testFlag(Qt::AltModifier);
    if (ev->button() == Qt::MiddleButton || (ev->button() == Qt::LeftButton && pan)) {
        if (zoom > 1.0) {
            panButton = ev->button();
            panStart = ev->pos();
            panOrigin = area().topLeft();
            updateCursor();
        }
        return;
    }
    if (ev->button() != Qt::LeftButton || !area().contains(ev->pos()))
        return;
    anchor = ev->pos();
    drag = QRect(anchor, anchor);
    gesture = Create;
    if (tool != "layer" || !e->layer() || ev->modifiers().testFlag(Qt::ShiftModifier))
        return;
    initial = overlayRect();
    for (auto point :
         {initial.topLeft(), initial.topRight(), initial.bottomLeft(), initial.bottomRight()}) {
        if ((point - anchor).manhattanLength() <= 14) {
            gesture = Resize;
            anchor = initial.topLeft() + initial.bottomRight() - point;
            drag = initial;
            return;
        }
    }
    if (initial.contains(anchor)) {
        gesture = Move;
        drag = initial;
    }
}
void Monitor::mouseMoveEvent(QMouseEvent *ev) {
    if (panButton != Qt::NoButton) {
        setOrigin(panOrigin + ev->pos() - panStart, area().size());
        return;
    }
    if (drag.isNull())
        return;
    auto view = area();
    if (gesture == Move) {
        drag = initial.translated(ev->pos() - anchor);
        drag.moveLeft(qBound(view.left(), drag.left(), view.right() - drag.width() + 1));
        drag.moveTop(qBound(view.top(), drag.top(), view.bottom() - drag.height() + 1));
    } else
        drag = QRect(anchor, ev->pos()).normalized().intersected(view);
    update();
}
void Monitor::mouseReleaseEvent(QMouseEvent *ev) {
    if (panButton != Qt::NoButton && panButton == ev->button()) {
        mouseMoveEvent(ev);
        panButton = Qt::NoButton;
        updateCursor();
        return;
    }
    if (ev->button() != Qt::LeftButton || drag.isNull())
        return;
    mouseMoveEvent(ev);
    auto view = area();
    if (drag.width() > 3 && drag.height() > 3) {
        auto scale = [](int v, int n, int extent) { return qRound(v * double(extent) / n / 2) * 2; };
        int x = scale(drag.x() - view.x(), view.width(), 1920),
            y = scale(drag.y() - view.y(), view.height(), 1080);
        int w = qMin(1920 - x, scale(drag.width(), view.width(), 1920)),
            h = qMin(1080 - y, scale(drag.height(), view.height(), 1080));
        if (gesture == Move && e->layer()) {
            w = e->layer()->rect.width();
            h = e->layer()->rect.height();
            x = qMin(x, 1920 - w);
            y = qMin(y, 1080 - h);
        }
        if (w >= 2 && h >= 2 && (gesture == Create || drag != initial))
            e->rectangle({x, y, w, h});
    }
    drag = {};
    update();
}
Timeline::Timeline(Editor *editor) : e(editor) {
    setMinimumHeight(126);
    setFocusPolicy(Qt::ClickFocus);
}
void Timeline::resetDrag() {
    source = anchor = clip = drop = at = proposed = -1;
    scrub = validDrop = single = false;
    update();
}
int Timeline::bookmarkAt(int row, QPoint point) const {
    if (point.y() > yFor(row) + 9)
        return -1;
    for (int frame : e->project.tracks.at(row).marks.keys()) {
        int dx = point.x() - xFor(frame);
        if (frame < e->project.length() && dx >= -2 && dx <= 8)
            return frame;
    }
    return -1;
}
double Timeline::scale() const {
    return double(qMax(1, width() - head - 14)) / qMax(300, e->project.length());
}
int Timeline::xFor(int n) const { return head + qRound(n * scale()); }
int Timeline::frameAt(int x) const {
    // Match xFor's rounded clip edges, including the first pixel after a split.
    return qBound(0, int((x - head + 0.5) / scale()), qMax(0, e->project.length() - 1));
}
int Timeline::trackAt(int y) const {
    if (y < ruler)
        return -1;
    return int(e->project.tracks.size()) - 1 - (y - ruler) / heightPer;
}
int Timeline::yFor(int row) const { return ruler + (e->project.tracks.size() - 1 - row) * heightPer; }
void Timeline::paintEvent(QPaintEvent *event) {
    QPainter p(this);
    p.fillRect(rect(), QColor("#111620"));
    p.setFont(QFont("Arial", 11));
    p.setPen(QColor("#94a7c2"));
    p.drawText(15, 19, "TRACKS     " + QString::number(e->project.tracks.size()));
    int step = 1;
    while (step * scale() * fps < 52)
        step *= 2;
    for (int t = 0; t * fps < qMax(e->project.length(), 300); t += step) {
        int x = xFor(t * fps);
        p.setPen(QColor("#273043"));
        p.drawLine(x, 20, x, height());
        p.setPen(QColor("#96a6be"));
        p.drawText(x + 4, 17, QString::number(t) + "s");
    }
    if (e->project.tracks.isEmpty()) {
        p.setPen(QColor("#7c8aa4"));
        p.drawText(rect(), Qt::AlignCenter, "No layers yet");
    }
    const bool ripple = validDrop && source == drop && !single;
    for (int row = 0; row < e->project.tracks.size(); row++) {
        const Layer &l = e->project.tracks.at(row);
        int y = yFor(row);
        if (!event->rect().intersects({0, y, width(), heightPer}))
            continue;
        QColor accent(l.video() ? "#6eb4ff" : l.kind == "blur" ? "#f4ae6b" : "#57d7bc");
        p.fillRect(0, y, head - 1, heightPer - 1, QColor(row == e->active ? "#273d5a" : "#1b2432"));
        p.fillRect(0, y, 3, heightPer - 1, row == e->active ? accent : QColor("#242e40"));
        p.setPen(accent);
        p.drawText(12, y + 25, l.video() ? "V" : l.kind == "blur" ? "FX" : "A");
        p.setPen(Qt::white);
        p.drawText(37, y + 25, p.fontMetrics().elidedText(l.name, Qt::ElideMiddle, 103));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(l.enabled ? accent : QColor("#788599"), 1.5));
        p.drawEllipse(QPoint(155, y + 20), 6, 6);
        if (l.enabled) {
            p.setBrush(accent);
            p.drawEllipse(QPoint(155, y + 20), 2, 2);
            p.setBrush(Qt::NoBrush);
        }
        p.setPen(QPen(QColor(l.locked ? "#ffbd6d" : "#9caec8"), 1.5));
        p.drawRoundedRect(QRect(177, y + 18, 12, 10), 2, 2);
        p.drawArc(QRect(179, y + 11, 8, 13), 0, (l.locked ? 180 : 115) * 16);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setOpacity(l.enabled ? (l.locked ? .62 : 1) : .35);
        const bool previewMove = ripple && source == row;
        const int shift = previewMove ? proposed - l.clips.at(clip).at : 0;
        for (int i = 0; i < l.clips.size(); ++i) {
            const auto &c = l.clips.at(i);
            const bool follows = previewMove && i >= clip;
            const int start = c.at + (follows ? shift : 0);
            const QColor color = follows ? QColor("#5ce3ba") : accent;
            QRect r(xFor(start), y + 4, qMax(1, xFor(start + c.length) - xFor(start) - 2), heightPer - 8);
            p.setPen(Qt::NoPen);
            p.setBrush(color.darker(240));
            p.drawRoundedRect(r, 5, 5);
            p.fillRect(r.adjusted(0, 0, 0, -r.height() + 3), color);
            p.setBrush(Qt::NoBrush);
            p.setPen(QColor("#f1f7ff"));
            QString name = c.file.isEmpty() ? "Blur  " + QString::number(l.strength) + "%"
                                            : QFileInfo(c.file).fileName();
            if (c.speed != 100)
                name.prepend(c.speedLabel() + "  ");
            if (c.sound && l.video())
                name += "   ♪";
            if (r.width() > 20)
                p.drawText(r.adjusted(9, 3, -5, 0), Qt::AlignVCenter | Qt::AlignLeft,
                           p.fontMetrics().elidedText(name, Qt::ElideMiddle, r.width() - 14));
        }
        p.setOpacity(1);
        if (e->hasSelection && e->project.length() &&
            (e->scope->currentIndex() ? !l.locked : e->active == row)) {
            QRect sel(xFor(e->a + shift), y + 2,
                      qMax(2, xFor(e->b + shift) - xFor(e->a + shift) - 1), heightPer - 5);
            p.fillRect(sel, QColor(254, 196, 78, 40));
            p.setPen(QColor("#ffd477"));
            p.drawRect(sel);
        }
        for (int frame : l.marks.keys()) {
            if (frame >= e->project.length())
                continue;
            int x = xFor(frame);
            p.setPen(QColor("#ffdf7b"));
            p.drawLine(x, y, x, y + heightPer - 1);
            p.fillRect(x, y, 8, 6, QColor("#ffdf7b"));
        }
    }
    if (!ripple && clip >= 0 && drop >= 0 && at >= 0) {
        int len = e->project.tracks.at(source).clips.at(clip).length;
        p.fillRect(xFor(validDrop ? proposed : at), yFor(drop) + 4, qMax(2, xFor(len) - head),
                   heightPer - 8, validDrop ? QColor(92, 227, 186, 160) : QColor(238, 86, 95, 160));
    }
    int x = xFor(e->pos);
    p.setPen(QPen(QColor("#ff6c79"), 2));
    p.drawLine(x, 20, x, height());
    p.fillRect(x - 4, 18, 9, 6, QColor("#ff6c79"));
}
void Timeline::mouseDoubleClickEvent(QMouseEvent *ev) {
    // Header buttons, bookmarks and ruler actions already ran on the first press.
    const int row = trackAt(ev->pos().y());
    if (row >= 0 && ev->pos().x() >= head && bookmarkAt(row, ev->pos()) < 0)
        mousePressEvent(ev);
}
void Timeline::mousePressEvent(QMouseEvent *ev) {
    if (ev->button() != Qt::LeftButton)
        return;
    resetDrag();
    e->stop();
    source = trackAt(ev->pos().y());
    int x = ev->pos().x(), n = frameAt(x);
    if (source < 0) {
        if (x >= head) {
            scrub = true;
            e->seek(n);
        }
        return;
    }
    const auto &l = e->project.tracks.at(source);
    int mark = bookmarkAt(source, ev->pos());
    if (mark >= 0) {
        e->choose(source);
        e->seek(mark);
        return;
    }
    if (x >= head && l.locked) {
        e->info("This track is locked.");
        return;
    }
    e->choose(source);
    e->tabs->setCurrentIndex(0);
    if (x < head) {
        if (x >= 170)
            e->edit("lock");
        else if (x >= 140)
            e->edit("visible");
        return;
    }
    e->scope->setCurrentIndex(0);
    const bool canMove = moving || ev->modifiers().testFlag(Qt::AltModifier);
    if (canMove || ev->type() == QEvent::MouseButtonDblClick) {
        // frameAt clamps to the last frame, even in the empty area past the project.
        const int index = x < xFor(e->project.length()) ? l.index(n) : -1;
        if (index < 0) {
            e->seek(n);
            return;
        }
        const auto &piece = l.clips.at(index);
        if (canMove) {
            clip = index;
            delta = n - piece.at;
            pressPoint = ev->pos();
        }
        e->selectRange(piece.at, piece.end(), n);
    } else {
        anchor = n;
        e->selectRange(n, n + 1, n);
    }
}
void Timeline::mouseMoveEvent(QMouseEvent *ev) {
    int n = frameAt(ev->pos().x());
    if (scrub)
        e->seek(n);
    else if (anchor >= 0) {
        e->selectRange(qMin(anchor, n), qMax(anchor, n) + 1, n);
    } else if (clip >= 0) {
        if (at < 0 && (ev->pos() - pressPoint).manhattanLength() < QApplication::startDragDistance())
            return;
        drop = trackAt(ev->pos().y());
        single = ev->modifiers().testFlag(Qt::ShiftModifier);
        at = qMax(0, int((ev->pos().x() - head + 0.5) / scale()) - delta);
        validDrop = false;
        if (drop >= 0) {
            try {
                auto next = e->project;
                proposed = next.move(source, clip, drop, at, true, single);
                validDrop = true;
                const auto &track = next.tracks.at(drop);
                int count = source == drop && !single ? int(track.clips.size()) - clip : 1;
                e->info(count > 1 ? QString("Move %1 clips starting at frame %2").arg(count).arg(proposed)
                                  : QString("Drop on %1 at frame %2").arg(track.name).arg(proposed));
            } catch (const std::exception &err) {
                e->info(err.what());
            }
        }
        update();
    }
}
void Timeline::mouseReleaseEvent(QMouseEvent *ev) {
    if (ev->button() != Qt::LeftButton)
        return;
    if (clip >= 0 && drop >= 0 && validDrop &&
        (source != drop || proposed != e->project.tracks.at(source).clips.at(clip).at))
        e->moveClip(source, clip, drop, at, true, single);
    resetDrag();
}
void Timeline::contextMenuEvent(QContextMenuEvent *ev) {
    int row = trackAt(ev->pos().y());
    if (row < 0)
        return;
    int frame = ev->pos().x() >= head ? frameAt(ev->pos().x()) : e->pos;
    int mark = bookmarkAt(row, ev->pos());
    if (mark >= 0)
        frame = mark;
    e->choose(row);
    if (ev->pos().x() >= head && (!e->hasSelection || frame < e->a || frame >= e->b))
        e->selectRange(frame, frame + 1, frame);
    e->layerMenu(ev->globalPos(), frame);
}
