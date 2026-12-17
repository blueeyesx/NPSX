#pragma once
// DSA: gambar langsung ke layar Symbian, melewati window server. Di luar Symbian = tidak aktif.
class QImage; class QWidget; class DsaImpl;
class Dsa {
public:
    Dsa(); ~Dsa();
    bool open(QWidget* w);      // false bila tidak tersedia
    void close();
    QImage* begin();            // kanvas seukuran layar; 0 bila DSA sedang dihentikan sistem
    void end();                 // kirim kanvas ke layar
    bool isOpen() const { return d != 0; }
private:
    DsaImpl* d;
};
