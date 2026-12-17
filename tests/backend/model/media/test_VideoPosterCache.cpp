// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#include <QtTest/QtTest>

#include <QColor>
#include <QImage>

#include "model/media/VideoPosterCache.h"


class test_VideoPosterCache : public QObject
{
    Q_OBJECT

private slots:
    void null_image();
    void flat_frames();
    void black_opening_with_noise();
    void real_picture();
};


namespace {

QImage filled(const QColor& color)
{
    QImage image(64, 64, QImage::Format_RGB32);
    image.fill(color);
    return image;
}

QImage split(const QColor& left, const QColor& right)
{
    QImage image(64, 64, QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x)
            image.setPixelColor(x, y, x < image.width() / 2 ? left : right);
    }
    return image;
}

} // namespace


void test_VideoPosterCache::null_image()
{
    QVERIFY(!model::still_shows_picture(QImage()));
}


// A still of one colour is no still: black is the empty pane, white is a flash
void test_VideoPosterCache::flat_frames()
{
    QVERIFY(!model::still_shows_picture(filled(Qt::black)));
    QVERIFY(!model::still_shows_picture(filled(Qt::white)));
    QVERIFY(!model::still_shows_picture(filled(QColor(20, 20, 20))));
}


// Clips often open on black, or fade in from it: the encoder's noise gives such a frame a small luma range, but it
// stays dark
void test_VideoPosterCache::black_opening_with_noise()
{
    QImage image(64, 64, QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const int noise = (x * 7 + y * 3) % 13;   // 0..12
            image.setPixelColor(x, y, QColor(noise, noise, noise));
        }
    }
    QVERIFY(!model::still_shows_picture(image));
}


void test_VideoPosterCache::real_picture()
{
    QVERIFY(model::still_shows_picture(split(QColor(10, 10, 10), QColor(220, 220, 220))));
    QVERIFY(model::still_shows_picture(split(QColor(30, 60, 120), QColor(200, 90, 40))));
}


QTEST_MAIN(test_VideoPosterCache)
#include "test_VideoPosterCache.moc"
