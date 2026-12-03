#pragma once
#include "Model/Project.h"
#include "Audio/Engine.h"
#include "Audio/PluginHost.h"

// Bündelt alles, was die Oberfläche braucht.
struct App
{
    App()
    {
        auto* s = props.getUserSettings();
        std::unique_ptr<XmlElement> saved;
        if (s != nullptr) saved = s->getXmlValue ("audioDevice");

        deviceManager.initialise (0, 2, saved.get(), true);
        player.setSource (&engine);
        deviceManager.addAudioCallback (&player);

        host.applyTemplate (0);   // Start: Frenchcore-Vorlage
    }

    ~App()
    {
        if (auto* s = props.getUserSettings())
            if (auto xml = deviceManager.createStateXml())
                s->setValue ("audioDevice", xml.get());
        props.saveIfNeeded();

        engine.stop();
        deviceManager.removeAudioCallback (&player);
        player.setSource (nullptr);
        host.closeAllEditors();
    }

    ApplicationProperties props;
    bool propsReady = setupProps();
    Project project;
    Engine engine { project };
    PluginHost host { project, engine, props };
    AudioDeviceManager deviceManager;
    AudioSourcePlayer player;
    File currentFile;

private:
    bool setupProps()
    {
        PropertiesFile::Options o;
        o.applicationName = "Coil";
        o.filenameSuffix = ".settings";
        o.folderName = "Coil";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = PropertiesFile::storeAsXML;
        props.setStorageParameters (o);
        return true;
    }
};
