#pragma once

#include <QIcon>
#include <QPainter>
#include <QPainterPath>

namespace a2ui {

// Draw on a 24-unit grid so Qt 5.12 needs no SVG plugin or icon font.
enum class Glyph {
    Brand, Spark, User, Send, Grid, Edit, Import, Export, Reset, Pulse, History,
    Calculator, Stats, Clock, Note, Points, Overview, Trend, Alarm, Detail,
    Move, Remove, Close
};

inline QPixmap symbol(Glyph glyph, QColor ink = QColor("#08756D"), int size = 18)
{
    QPixmap image(size * 2, size * 2);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24., size / 24.);
    p.setPen(QPen(ink, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const auto path = [&p](std::initializer_list<QPointF> points) {
        p.drawPolyline(points.begin(), int(points.size()));
    };
    switch (glyph) {
    case Glyph::Brand:
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawRoundedRect(QRectF(0,0,24,24), 7, 7);
        p.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        path({{5,14},{12,18},{19,14}});
        p.setBrush(Qt::white);
        path({{5,10},{12,6},{19,10},{12,14},{5,10}});
        break;
    case Glyph::Spark: {
        QPainterPath star;
        star.moveTo(10,3);
        star.cubicTo(11,10,12,11,18,12);
        star.cubicTo(12,13,11,14,10,21);
        star.cubicTo(9,14,8,13,2,12);
        star.cubicTo(8,11,9,10,10,3);
        p.drawPath(star);
        p.drawLine(17,5,21,5); p.drawLine(19,3,19,7);
        break;
    }
    case Glyph::User:
        p.drawEllipse(8,3,8,8);
        p.drawArc(4,14,16,13,0,180*16);
        break;
    case Glyph::Send:
        path({{4,11},{20,4},{14,21},{11,14},{4,11}});
        p.drawLine(11,14,20,4);
        break;
    case Glyph::Grid:
        for (int x : {3,14}) for (int y : {3,14}) p.drawRoundedRect(x,y,7,7,1,1);
        break;
    case Glyph::Edit:
        path({{4,16},{17,3},{21,7},{8,20},{3,21},{4,16}});
        p.drawLine(14,6,18,10); p.drawLine(13,20,21,20);
        break;
    case Glyph::Import:
    case Glyph::Export:
        path({{3,15},{3,20},{21,20},{21,15}});
        p.drawLine(12,3,12,15);
        if (glyph == Glyph::Import) path({{7,10},{12,15},{17,10}});
        else path({{7,8},{12,3},{17,8}});
        break;
    case Glyph::History:
    case Glyph::Reset:
        p.drawArc(3,3,18,18,180*16,305*16);
        path({{3,5},{3,12},{9,12}});
        if (glyph == Glyph::History) path({{12,7},{12,12},{15,15}});
        break;
    case Glyph::Pulse:
        path({{2,12},{6,12},{10,3},{14,21},{18,12},{22,12}});
        break;
    case Glyph::Calculator:
        p.drawRoundedRect(5,2,14,20,3,3);
        p.drawLine(9,7,15,7);
        for (int x : {9,12,15}) for (int y : {12,16}) p.drawPoint(x,y);
        break;
    case Glyph::Stats:
        p.drawLine(5,19,5,12); p.drawLine(12,19,12,4); p.drawLine(19,19,19,9);
        break;
    case Glyph::Clock:
        p.drawEllipse(3,3,18,18);
        path({{12,6},{12,12},{16,14}});
        break;
    case Glyph::Note:
        path({{4,3},{20,3},{20,15},{14,21},{4,21},{4,3}});
        path({{14,21},{14,15},{20,15}}); p.drawLine(8,8,16,8); p.drawLine(8,12,12,12);
        break;
    case Glyph::Points:
        for (int y : {6,12,18}) { p.drawPoint(4,y); p.drawLine(9,y,20,y); }
        break;
    case Glyph::Overview:
        p.drawArc(3,4,18,18,-32*16,244*16);
        p.drawLine(12,14,17,9); p.drawLine(5,19,19,19);
        break;
    case Glyph::Trend:
        path({{3,4},{3,20},{21,20}});
        path({{6,14},{11,9},{15,12},{21,5}});
        break;
    case Glyph::Alarm:
        p.drawArc(6,4,12,12,0,180*16);
        path({{6,10},{5,15},{3,17},{21,17},{19,15},{18,10}});
        p.drawLine(11,21,13,21); p.drawPoint(12,2);
        break;
    case Glyph::Detail:
        p.drawEllipse(3,3,18,18);
        p.drawLine(12,7,12,13); p.drawPoint(12,17);
        break;
    case Glyph::Move:
        p.drawLine(12,4,12,20); p.drawLine(4,12,20,12);
        path({{9,7},{12,4},{15,7}}); path({{9,17},{12,20},{15,17}});
        path({{7,9},{4,12},{7,15}}); path({{17,9},{20,12},{17,15}});
        break;
    case Glyph::Remove:
        p.drawLine(4,6,20,6);
        path({{9,6},{9,3},{15,3},{15,6}});
        path({{6,6},{7,21},{17,21},{18,6}});
        p.drawLine(10,10,10,17); p.drawLine(14,10,14,17);
        break;
    case Glyph::Close:
        p.drawLine(5,5,19,19); p.drawLine(19,5,5,19);
        break;
    }
    return image;
}

} // namespace a2ui
