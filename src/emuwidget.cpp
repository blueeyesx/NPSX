bool EmuWidget::start(const QString& romPath) {
    if (!Core::get().loadGame(romPath)) {
        return false;
    }

    m_paused = false;
    m_menuOpen = false;
    m_fps = 0;
    m_frames = 0;
    m_fpsTimer.start();

    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_NoSystemBackground, true);

    if (window()) {
        window()->setGeometry(0, 0, 640, 480);
        window()->showFullScreen();
    }
    setGeometry(0, 0, 640, 480);
    showFullScreen();
    raise();
    activateWindow();
    setFocus();

    layoutButtons();
    buildPadPixmaps();
    layoutMenu();

    m_timer.start(16);
    update();
    return true;
}

void EmuWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);

    const QImage& f = Core::get().frame();
    if (f.isNull()) {
        p.fillRect(rect(), Qt::black);
    } else {
        QRect r = targetRect(f);

        // Bersihkan area tepi hitam (pillarbox / letterbox) secara solid tanpa sisa buffer
        if (r.left() > 0) {
            p.fillRect(0, 0, r.left(), height(), Qt::black);
            p.fillRect(r.right() + 1, 0, width() - r.right() - 1, height(), Qt::black);
        }
        if (r.top() > 0) {
            p.fillRect(0, 0, width(), r.top(), Qt::black);
            p.fillRect(0, r.bottom() + 1, width(), height() - r.bottom() - 1, Qt::black);
        }

        // Gambar frame game 100% solid (menimpa piksel lama tanpa blending)
        p.drawImage(r, f);
    }

    // Kembalikan ke SourceOver untuk overlay teks FPS, tombol sentuh, dan menu pause
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);

    if (m_showFps) {
        p.setPen(Qt::yellow);
        p.drawText(8, 18, QString("FPS %1").arg(m_fps));
    }

    if (m_touchEnabled) {
        drawTouchControls(p);
    }

    if (m_menuOpen) {
        drawPauseMenu(p);
    }
}
