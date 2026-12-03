#pragma once
#include "../App.h"
#include "Widgets.h"

// WAV-Export mit Fortschrittsfenster. Entfernt waehrend des Renderns den Audio-Callback vom Geraet
// (die Engine rendert dann offline in einem Hintergrund-Thread) und haengt ihn danach wieder an.
class WavExportJob : public ThreadWithProgressWindow
{
public:
    static void start (App& a, const File& target, double seconds, double tail)
    {
        auto* job = new WavExportJob (a, target, seconds, tail);
        job->begin();
    }

    void run() override
    {
        const double t0 = Time::getMillisecondCounterHiRes();
        ok = app.engine.renderToWav (file, seconds, tail, [this] (double p)
        {
            setProgress (p);
            return ! threadShouldExit();
        });
        elapsed = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    }

    void threadComplete (bool cancelled) override
    {
        app.deviceManager.addAudioCallback (&app.player);   // Audio wieder an
        if (cancelled || ! ok)
        {
            file.deleteFile();
            if (! cancelled)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Export", DE ("Die Datei konnte nicht geschrieben werden."));
        }
        else
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Export fertig",
                                              file.getFullPathName() + "\n(" + String (seconds, 1) + " s Musik in "
                                                  + String (elapsed, 1) + " s gerendert)");
        }
        delete this;
    }

private:
    WavExportJob (App& a, const File& f, double s, double t)
        : ThreadWithProgressWindow ("Exportiere WAV ...", true, true, 5000, "Abbrechen"),
          app (a), file (f), seconds (s), tail (t)
    {
        setStatusMessage (f.getFileName());
    }

    void begin()
    {
        app.engine.stop();
        app.deviceManager.removeAudioCallback (&app.player);
        // Die Engine braucht eine gueltige Abtastrate / vorbereitete Plugins:
        app.engine.prepareToPlay (kMaxChunk, app.engine.getSampleRate());
        launchThread();
    }

    App& app;
    File file;
    double seconds, tail, elapsed = 0.0;
    bool ok = false;
};
