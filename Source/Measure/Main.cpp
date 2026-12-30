// Cyber Room Measure: asistente de medicion de monitores
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Common/Dsp.h"

namespace
{
const juce::Colour purple (0xffc24dff), blue (0xff22b8ff), white (0xffe8e6f2), grey (0xff9a96ad);
constexpr int numPoints = 9, minPoints = 3;
constexpr double sweepSeconds = 5.0;

struct Spot { const char* name; float x, y; };
const Spot spots[numPoints] = {
    { "Centro: tu posicion de mezcla, a la altura de los oidos", 0, 0 },
    { "30 cm a la izquierda del centro", -1, 0 },
    { "30 cm a la derecha del centro", 1, 0 },
    { "30 cm hacia adelante (hacia los monitores)", 0, -1 },
    { "30 cm hacia atras", 0, 1 },
    { "Centro, 20 cm mas arriba", -0.55f, -0.55f },
    { "Centro, 20 cm mas abajo", 0.55f, 0.55f },
    { "30 cm a la izquierda y 20 cm adelante", -1, -0.7f },
    { "30 cm a la derecha y 20 cm adelante", 1, -0.7f } };
}

class MeasureComponent : public juce::Component,
                         private juce::AudioIODeviceCallback,
                         private juce::Timer
{
public:
    MeasureComponent()
    {
        devices.initialise (2, 2, nullptr, true);
        selector = std::make_unique<juce::AudioDeviceSelectorComponent> (devices, 1, 8, 2, 2, false, false, false, false);
        addAndMakeVisible (*selector);

        micChannel.addItem ("Microfono en la 1a entrada activa", 1);
        micChannel.addItem ("Microfono en la 2a entrada activa", 2);
        micChannel.setSelectedId (1);
        addAndMakeVisible (micChannel);

        for (auto* b : { &noiseButton, &calButton, &measureButton, &undoButton, &saveButton, &resetButton })
            addAndMakeVisible (*b);

        noiseButton.setClickingTogglesState (true);
        noiseButton.onClick = [this]
        {
            if (mode.load() == sweeping) return;
            mode = noiseButton.getToggleState() ? noise : idle;
        };
        calButton.onClick = [this] { loadMicCalibration(); };
        measureButton.onClick = [this] { startMeasurement(); };
        undoButton.onClick = [this]
        {
            if (mode.load() == sweeping || left.empty()) return;
            left.pop_back();
            right.pop_back();
            say ("Punto borrado. Vuelve a medirlo.");
        };
        saveButton.onClick = [this] { saveProfile(); };
        resetButton.onClick = [this]
        {
            if (mode.load() == sweeping) return;
            left.clear();
            right.clear();
            say ("Medicion reiniciada.");
        };

        say ("1) Elige tu interfaz. 2) Activa +48V. 3) Baja los monitores y prueba el nivel. Cierra REAPER antes de medir.");
        devices.addAudioCallback (this);
        setSize (980, 700);
        startTimerHz (20);
    }

    ~MeasureComponent() override { devices.removeAudioCallback (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff121119));
        g.setColour (purple);
        g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
        g.drawText ("CYBER ROOM MEASURE", 0, 10, getWidth(), 36, juce::Justification::centred);

        const int done = (int) left.size(), current = juce::jmin (done, numPoints - 1);
        g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
        g.setColour (white);
        g.drawFittedText (done < numPoints ? "Punto " + juce::String (current + 1) + " de " + juce::String (numPoints)
                                                 + ": " + spots[current].name
                                           : juce::String ("Los 9 puntos estan medidos. Guarda el perfil."),
                          420, 60, 540, 50, juce::Justification::centred, 2);

        const float cx = 690.0f, cy = 290.0f, s = 110.0f;
        g.setColour (blue);
        g.fillRoundedRectangle (cx - 200, cy - 160, 50, 34, 5.0f);
        g.fillRoundedRectangle (cx + 150, cy - 160, 50, 34, 5.0f);
        g.setColour (juce::Colour (0xff121119));
        g.drawText ("L", (int) cx - 200, (int) cy - 160, 50, 34, juce::Justification::centred);
        g.drawText ("R", (int) cx + 150, (int) cy - 160, 50, 34, juce::Justification::centred);
        g.setColour (grey);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText ("Vista desde arriba", (int) cx - 100, (int) cy - 155, 200, 20, juce::Justification::centred);

        for (int i = 0; i < numPoints; ++i)
        {
            const float r = i == current && done < numPoints ? 17.0f : 13.0f;
            const float x = cx + spots[i].x * s, y = cy + spots[i].y * s;
            g.setColour (i < done ? purple : (i == done ? blue : juce::Colour (0xff34323f)));
            g.fillEllipse (x - r, y - r, r * 2, r * 2);
            g.setColour (white);
            g.drawText (juce::String (i + 1), (int) (x - r), (int) (y - r), (int) (r * 2), (int) (r * 2),
                        juce::Justification::centred);
        }

        // Medidor de entrada (-60 a 0 dBFS)
        const float db = juce::Decibels::gainToDecibels (level.load(), -60.0f);
        g.setColour (juce::Colour (0xff23212f));
        g.fillRoundedRectangle (440, 440, 500, 18, 4.0f);
        g.setColour (db > -3.0f ? juce::Colours::red : blue);
        g.fillRoundedRectangle (440, 440, 500 * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f), 18, 4.0f);
        g.setColour (white);
        g.drawText ("Entrada del microfono: " + juce::String (db, 1) + " dBFS (ideal con ruido: -30 a -15)",
                    440, 462, 500, 20, juce::Justification::centred);

        g.setFont (juce::Font (juce::FontOptions (15.0f)));
        g.drawFittedText (status, 40, 610, getWidth() - 80, 70, juce::Justification::centred, 3);
    }

    void resized() override
    {
        selector->setBounds (20, 60, 390, 420);
        micChannel.setBounds (60, 490, 320, 26);
        juce::TextButton* row[] = { &noiseButton, &calButton, &measureButton, &undoButton, &saveButton, &resetButton };
        for (int i = 0; i < 6; ++i)
            row[i]->setBounds (24 + i * 156, 555, 148, 38);
    }

private:
    enum Mode { idle, noise, sweeping, finished, aborted };

    void say (const juce::String& s) { status = s; repaint(); }

    void startMeasurement()
    {
        if (mode.load() == sweeping) return;
        auto* device = devices.getCurrentAudioDevice();
        if (device == nullptr || device->getActiveInputChannels().isZero()
            || device->getActiveOutputChannels().countNumberOfSetBits() < 2)
        {
            say ("Activa una entrada y dos salidas en la configuracion de audio.");
            return;
        }
        if ((int) left.size() >= numPoints) { say ("Ya estan los 9 puntos. Guarda el perfil."); return; }

        noiseButton.setToggleState (false, juce::dontSendNotification);
        mode = idle;
        {
            const juce::ScopedLock sl (devices.getAudioCallbackLock());
            sampleRate = device->getCurrentSampleRate();
            sweep = cyber::makeSweep (sampleRate, sweepSeconds, 0.25);
            lead = (size_t) (sampleRate * 0.5);
            segment = lead + sweep.size() + (size_t) (sampleRate * 1.5);
            record.assign (segment * 2, 0.0f);
            position = 0;
            clipped = false;
            micIndex = micChannel.getSelectedId() - 1;
            mode = sweeping;
        }
        say ("Midiendo... no te muevas ni hagas ruido. Suena primero el izquierdo y luego el derecho.");
    }

    void finishMeasurement()
    {
        mode = idle;
        const auto mid = record.begin() + (long) segment;
        const std::vector<float> recL (record.begin(), mid), recR (mid, record.end());
        float peakL = 0.0f, peakR = 0.0f;
        for (float v : recL) peakL = juce::jmax (peakL, std::abs (v));
        for (float v : recR) peakR = juce::jmax (peakR, std::abs (v));

        if (clipped) { say ("El microfono saturo. Baja la ganancia y repite este punto."); return; }
        if (juce::jmin (peakL, peakR) < 0.01f)
        {
            say ("Casi no llega senal. Revisa +48V, la entrada elegida y el volumen, y repite.");
            return;
        }
        const auto a = cyber::analyseSweep (recL, sweep, sampleRate);
        const auto b = cyber::analyseSweep (recR, sweep, sampleRate);
        if (juce::jmin (a.snrDb, b.snrDb) < 30.0)
        {
            say ("Ruido detectado (o senal muy baja). Repite este punto.");
            return;
        }
        left.push_back (a.power);
        right.push_back (b.power);
        say ((int) left.size() < numPoints ? "Punto correcto. Mueve el microfono al siguiente y pulsa MEDIR."
                                           : "Medicion completa. Pulsa GUARDAR PERFIL.");
    }

    cyber::Profile buildProfile() const
    {
        cyber::Profile p;
        p.freq = cyber::makeGrid();
        for (size_t i = 0; i < p.freq.size(); ++i)
        {
            double l = 0.0, r = 0.0;
            for (size_t n = 0; n < left.size(); ++n) { l += left[n][i]; r += right[n][i]; }
            const double cal = cyber::interp (micFreq, micDb, p.freq[i]);
            p.left.push_back (10.0 * std::log10 (l / (double) left.size() + 1.0e-20) - cal);
            p.right.push_back (10.0 * std::log10 (r / (double) right.size() + 1.0e-20) - cal);
        }
        cyber::normalise (p);
        return p;
    }

    void saveProfile()
    {
        if (mode.load() == sweeping) return;
        if ((int) left.size() < minPoints) { say ("Mide al menos 3 puntos (recomendado: 9)."); return; }
        const auto content = juce::String (cyber::writeProfile (buildProfile()));
        chooser = std::make_unique<juce::FileChooser> ("Guardar perfil",
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Mis monitores.cybercal"),
            "*.cybercal");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, content] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File()) return;
                f = f.withFileExtension ("cybercal");
                say (f.replaceWithText (content) ? "Guardado: " + f.getFullPathName() + ". Cargalo en el plugin."
                                                 : juce::String ("No se pudo guardar el archivo."));
            });
    }

    void loadMicCalibration()
    {
        chooser = std::make_unique<juce::FileChooser> ("Calibracion del microfono", juce::File(), "*.txt;*.cal;*.csv");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (! f.existsAsFile()) return;
                juce::StringArray lines;
                f.readLines (lines);
                std::vector<double> freqs, dbs;
                for (const auto& line : lines)
                {
                    if (! juce::CharacterFunctions::isDigit (line.trimStart()[0])) continue;
                    const auto v = cyber::numbersIn (line.toStdString());
                    if (v.size() >= 2 && (freqs.empty() || v[0] > freqs.back()))
                    {
                        freqs.push_back (v[0]);
                        dbs.push_back (v[1]);
                    }
                }
                if (freqs.size() < 8) { say ("Ese archivo no parece una calibracion de microfono."); return; }
                const double ref = cyber::interp (freqs, dbs, 1000.0);
                for (auto& d : dbs) d -= ref;
                micFreq = freqs;
                micDb = dbs;
                say ("Calibracion cargada: " + f.getFileName());
            });
    }

    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c)
            juce::FloatVectorOperations::clear (out[c], numSamples);

        const float* mic = numIn > 0 ? in[juce::jmin (micIndex.load(), numIn - 1)] : nullptr;
        float peak = 0.0f;
        const int m = mode.load();

        for (int i = 0; i < numSamples; ++i)
        {
            const float x = mic != nullptr ? mic[i] : 0.0f;
            peak = juce::jmax (peak, std::abs (x));

            if (m == noise && numOut >= 2)
            {
                // ruido rosa aproximado, bajo nivel
                const float white1 = random.nextFloat() * 2.0f - 1.0f;
                b0 = 0.99765f * b0 + white1 * 0.0990460f;
                b1 = 0.96300f * b1 + white1 * 0.2965164f;
                b2 = 0.57000f * b2 + white1 * 1.0526913f;
                out[0][i] = out[1][i] = (b0 + b1 + b2 + white1 * 0.1848f) * 0.04f;
            }
            else if (m == sweeping && position < record.size() && numOut >= 2)
            {
                const size_t channel = position / segment, t = position % segment;
                if (t >= lead && t - lead < sweep.size())
                    out[channel][i] = sweep[t - lead];
                record[position++] = x;
                if (std::abs (x) > 0.98f) clipped = true;
                if (position == record.size()) mode = finished;
            }
        }
        level = juce::jmax (peak, level.load() * 0.92f);
    }

    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override
    {
        int expected = sweeping;
        mode.compare_exchange_strong (expected, aborted);
    }

    void timerCallback() override
    {
        const int m = mode.load();
        if (m == finished) finishMeasurement();
        if (m == aborted) { mode = idle; say ("Cambio el dispositivo de audio. Repite el punto."); }
        repaint();
    }

    juce::AudioDeviceManager devices;
    std::unique_ptr<juce::AudioDeviceSelectorComponent> selector;
    juce::ComboBox micChannel;
    juce::TextButton noiseButton { "PROBAR NIVEL" }, calButton { "CAL. MICROFONO" }, measureButton { "MEDIR PUNTO" },
                     undoButton { "BORRAR ULTIMO" }, saveButton { "GUARDAR PERFIL" }, resetButton { "REINICIAR" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String status;

    std::atomic<int> mode { idle }, micIndex { 0 };
    std::atomic<float> level { 0.0f };
    std::atomic<bool> clipped { false };
    std::vector<float> sweep, record;
    size_t position = 0, segment = 1, lead = 0;
    double sampleRate = 48000.0;
    juce::Random random;
    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;

    std::vector<std::vector<double>> left, right;
    std::vector<double> micFreq, micDb;
};

class MeasureApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Cyber Room Measure"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    void initialise (const juce::String&) override { window = std::make_unique<Window>(); }
    void shutdown() override { window = nullptr; }

private:
    struct Window : public juce::DocumentWindow
    {
        Window() : DocumentWindow ("Cyber Room Measure", juce::Colour (0xff121119), DocumentWindow::closeButton
                                                                                    | DocumentWindow::minimiseButton)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MeasureComponent(), true);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (MeasureApplication)
