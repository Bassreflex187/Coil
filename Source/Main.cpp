#include "UI/MainComponent.h"

class CoilApplication : public JUCEApplication
{
public:
    const String getApplicationName() override    { return "Coil"; }
    const String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override    { return true; }

    void initialise (const String&) override
    {
        app = std::make_unique<App>();
        mainWindow = std::make_unique<MainWindow> (*app);
    }

    void shutdown() override
    {
        mainWindow = nullptr;   // erst Oberflaeche, dann Audio/Projekt
        app = nullptr;
    }

    void systemRequestedQuit() override { quit(); }

private:
    class MainWindow : public DocumentWindow
    {
    public:
        explicit MainWindow (App& a)
            : DocumentWindow ("Coil", col::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (a), true);
            setResizable (true, true);
            setResizeLimits (1000, 600, 4000, 3000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

    std::unique_ptr<App> app;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (CoilApplication)
