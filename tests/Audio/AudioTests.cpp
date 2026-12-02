#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"
#include "Asset/EditorAssetManager.h"
#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioSettings.h"
#include "Audio/AudioWorld.h"
#include "Core/FileSystem/PathText.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

using namespace Catalyst;

// Ses (roadmap 9.3): ses motoru cihazsız (Manual) kurulur, karışım render() ile okunup ölçülür.

namespace AudioTestTypes {
	class Jukebox : public Behaviour {
	public:
		AudioClip song;
		float volume = 1.0f;
	};

	// onStart'ta kaynağın çalıp çalmadığı (playOnStart onStart'lardan önce uygulanır).
	class StartProbe : public Behaviour {
	public:
		bool sawPlaying = false;
		bool started = false;
		void onStart() override {
			started = true;
			const AudioSource* source = getComponent<AudioSource>();
			sawPlaying = source && source->isPlaying();
		}
	};
}

using namespace AudioTestTypes;

namespace {
	constexpr uint32_t SampleRate = 48000;
	constexpr float Frame = 1.0f / 60.0f;
	constexpr uint64_t FrameSamples = SampleRate / 60;

	std::vector<float> sine(float seconds, float frequency, uint32_t sampleRate, float amplitude) {
		std::vector<float> samples(static_cast<size_t>(seconds * static_cast<float>(sampleRate)));
		for (size_t i = 0; i < samples.size(); ++i)
			samples[i] = amplitude * std::sin(2.0f * Mathf::PI * frequency * static_cast<float>(i) / static_cast<float>(sampleRate));
		return samples;
	}

	// 16 bit PCM WAV (tek kanal).
	std::string makeWav(const std::vector<float>& samples, uint32_t sampleRate) {
		std::string out;
		const auto u32 = [&](uint32_t value) {
			for (int i = 0; i < 4; ++i)
				out.push_back(static_cast<char>((value >> (8 * i)) & 0xFFu));
		};
		const auto u16 = [&](uint32_t value) {
			out.push_back(static_cast<char>(value & 0xFFu));
			out.push_back(static_cast<char>((value >> 8) & 0xFFu));
		};
		const uint32_t dataSize = static_cast<uint32_t>(samples.size() * 2);
		out += "RIFF";
		u32(36 + dataSize);
		out += "WAVEfmt ";
		u32(16);
		u16(1);					// PCM
		u16(1);					// kanal
		u32(sampleRate);
		u32(sampleRate * 2);	// bayt/saniye
		u16(2);					// blok
		u16(16);				// bit
		out += "data";
		u32(dataSize);
		for (const float sample : samples) {
			const long value = std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767.0f);
			u16(static_cast<uint32_t>(static_cast<int16_t>(value)) & 0xFFFFu);
		}
		return out;
	}

	std::vector<uint8_t> bytesOf(const std::string& text) {
		return std::vector<uint8_t>(text.begin(), text.end());
	}

	struct Levels {
		float left = 0.0f;
		float right = 0.0f;
		float sum() const { return left + right; }
	};

	// Karışımın sonraki frameCount frame'inin kanal başına RMS'i.
	Levels measure(uint64_t frameCount) {
		std::vector<float> buffer(static_cast<size_t>(frameCount) * 2);
		AudioEngine::render(buffer.data(), frameCount);
		double left = 0.0, right = 0.0;
		for (uint64_t i = 0; i < frameCount; ++i) {
			left += static_cast<double>(buffer[i * 2]) * buffer[i * 2];
			right += static_cast<double>(buffer[i * 2 + 1]) * buffer[i * 2 + 1];
		}
		return { static_cast<float>(std::sqrt(left / static_cast<double>(frameCount))), static_cast<float>(std::sqrt(right / static_cast<double>(frameCount))) };
	}

	struct AudioFixture {
		EditorAssetManager assets{ nullptr, nullptr };
		AssetManager* previous = AssetManager::getCurrent();

		AudioFixture() {
			AudioEngine::Config config;
			config.mode = AudioEngine::Mode::Manual;
			config.sampleRate = SampleRate;
			config.channels = 2;
			REQUIRE(AudioEngine::initialize(config));
			AssetManager::setCurrent(&assets);
		}
		~AudioFixture() {
			AssetManager::setCurrent(previous);
			AudioEngine::shutdown();
		}

		AudioClip tone(float seconds, float frequency = 440.0f, float amplitude = 0.5f) {
			return AudioClip(assets.createAudioClip(AudioClipData::fromSamples(sine(seconds, frequency, SampleRate, amplitude), 1, SampleRate), "Ton"));
		}

		// Bir oyun frame'i: script'ler ve ses dünyası, sonra o frame kadar ses.
		static void step(Scene& scene, int frames = 1) {
			for (int i = 0; i < frames; ++i) {
				SceneHost::updateRuntime(scene, Timestep(Frame));
				measure(FrameSamples);
			}
		}
	};

	Entity createListener(Scene& scene) {
		const Entity listener = scene.createEntity("Kulak");
		listener.addComponent<Camera>();
		listener.addComponent<AudioListener>();
		return listener;
	}

	size_t voiceCount(Scene& scene) {
		const AudioWorld* world = SceneHost::getAudio(scene);
		return world ? world->getVoiceCount() : 0;
	}
}

TEST_SUITE("Audio") {
	TEST_CASE("ses dosyası çözülür: WAV, süre, kanal, örnekleme hızı, dalga formu; bozuk dosya reddedilir") {
		const std::string wav = makeWav(sine(0.5f, 440.0f, 44100, 0.5f), 44100);
		std::string error;
		const std::shared_ptr<const AudioClipData> data = AudioClipData::decode(bytesOf(wav), AudioLoadType::Auto, &error);
		REQUIRE_MESSAGE(data, error);
		CHECK(data->channels == 1);
		CHECK(data->sampleRate == 44100);
		CHECK(data->frameCount == 22050);
		CHECK(data->getLength() == doctest::Approx(0.5f));
		CHECK_FALSE(data->compressed);
		CHECK(data->samples.size() == 22050);
		REQUIRE(data->waveform.size() == AudioClipData::WaveformResolution);
		const float peak = *std::max_element(data->waveform.begin(), data->waveform.end());
		CHECK(peak == doctest::Approx(0.5f).epsilon(0.02));

		// Sıkıştırılmış: dosyanın kendisi tutulur, süre ve dalga formu yine bilinir.
		const std::shared_ptr<const AudioClipData> compressed = AudioClipData::decode(bytesOf(wav), AudioLoadType::Compressed, &error);
		REQUIRE(compressed);
		CHECK(compressed->compressed);
		CHECK(compressed->samples.empty());
		CHECK(compressed->encoded.size() == wav.size());
		CHECK(compressed->frameCount == 22050);

		// Otomatik: 10 saniyeden uzunu sıkıştırılmış.
		const std::string longWav = makeWav(sine(11.0f, 220.0f, 8000, 0.25f), 8000);
		const std::shared_ptr<const AudioClipData> longClip = AudioClipData::decode(bytesOf(longWav), AudioLoadType::Auto, &error);
		REQUIRE(longClip);
		CHECK(longClip->compressed);
		CHECK(longClip->getLength() == doctest::Approx(11.0f));

		error.clear();
		CHECK(AudioClipData::decode(bytesOf("bu bir ses dosyası değil"), AudioLoadType::Auto, &error) == nullptr);
		CHECK_FALSE(error.empty());
		CHECK(AudioClipData::decode({}, AudioLoadType::Auto, &error) == nullptr);
	}

	TEST_CASE_FIXTURE(AudioFixture, "playOnStart: ilk frame'de çalar ve duyulur; oyun durunca susar") {
		{
			Scene scene("Ses");
			const Entity entity = scene.createEntity("Kaynak");
			AudioSource& source = entity.addComponent<AudioSource>();
			source.clip = tone(2.0f);
			CHECK_FALSE(source.isPlaying());
			entity.addComponent<StartProbe>();
			step(scene);
			CHECK(entity.getComponent<StartProbe>()->started);
			CHECK(entity.getComponent<StartProbe>()->sawPlaying);
			CHECK(entity.getComponent<AudioSource>()->isPlaying());
			CHECK(voiceCount(scene) == 1);
			const Levels playing = measure(4800);
			CHECK(playing.left > 0.2f);
			CHECK(playing.right > 0.2f);
			step(scene);
			CHECK(entity.getComponent<AudioSource>()->getTime() == doctest::Approx(0.1f + Frame).epsilon(0.05));

			SceneHost::stopRuntime(scene);
			CHECK(SceneHost::getAudio(scene) == nullptr);
			CHECK(measure(4800).sum() < 1.0e-4f);
		}
		// playOnStart kapalıysa ses yok; play() ile başlar.
		Scene scene("Ses");
		const Entity entity = scene.createEntity("Kaynak");
		AudioSource& source = entity.addComponent<AudioSource>();
		source.clip = tone(2.0f);
		source.playOnStart = false;
		step(scene, 3);
		CHECK_FALSE(entity.getComponent<AudioSource>()->isPlaying());
		CHECK(measure(4800).sum() < 1.0e-4f);
		entity.getComponent<AudioSource>()->play();
		CHECK(entity.getComponent<AudioSource>()->isPlaying());
		step(scene);
		CHECK(measure(4800).sum() > 0.2f);
	}

	TEST_CASE_FIXTURE(AudioFixture, "ses seviyesi, gruplar ve editörün sessize alması; önizleme gruplardan bağımsız") {
		Scene scene("Ses");
		const Entity effect = scene.createEntity("Efekt");
		effect.addComponent<AudioSource>().clip = tone(5.0f);
		const Entity music = scene.createEntity("Müzik");
		AudioSource& musicSource = music.addComponent<AudioSource>();
		musicSource.clip = tone(5.0f, 330.0f);
		musicSource.group = AudioGroup::Music;
		musicSource.playOnStart = false;
		step(scene);
		const float full = measure(4800).sum();
		CHECK(full > 0.2f);

		effect.getComponent<AudioSource>()->volume = 0.5f;
		step(scene);
		CHECK(measure(4800).sum() == doctest::Approx(full * 0.5f).epsilon(0.05));

		// Effects grubunu kısmak yalnızca efekti etkiler.
		effect.getComponent<AudioSource>()->volume = 1.0f;
		Audio::setVolume(AudioGroup::Effects, 0.0f);
		CHECK(Audio::getVolume(AudioGroup::Effects) == 0.0f);
		step(scene);
		CHECK(measure(4800).sum() < 1.0e-4f);
		music.getComponent<AudioSource>()->play();
		step(scene);
		CHECK(measure(4800).sum() > 0.2f);

		// Master hepsini; değerler 0..1'e sınırlanır.
		Audio::setVolume(AudioGroup::Effects, 1.0f);
		Audio::setVolume(AudioGroup::Master, 0.0f);
		step(scene);
		CHECK(measure(4800).sum() < 1.0e-4f);
		Audio::setVolume(AudioGroup::Master, 3.0f);
		CHECK(Audio::getVolume(AudioGroup::Master) == 1.0f);

		// Editörün sessize alması oyunun ana ses seviyesini değiştirmez; önizleme yine duyulur.
		AudioEngine::setMuted(true);
		CHECK(Audio::getVolume(AudioGroup::Master) == 1.0f);
		step(scene);
		CHECK(measure(4800).sum() < 1.0e-4f);
		AudioEngine::playPreview(AudioClipData::fromSamples(sine(1.0f, 550.0f, SampleRate, 0.5f), 1, SampleRate));
		CHECK(AudioEngine::isPreviewPlaying());
		CHECK(measure(4800).sum() > 0.2f);
		CHECK(AudioEngine::getPreviewTime() > 0.05f);
		AudioEngine::stopPreview();
		CHECK_FALSE(AudioEngine::isPreviewPlaying());
		AudioEngine::setMuted(false);
		step(scene);
		CHECK(measure(4800).sum() > 0.2f);

		// Proje ayarları.
		AudioSettings settings;
		settings.masterVolume = 0.25f;
		settings.musicVolume = 0.5f;
		AudioEngine::applySettings(settings);
		CHECK(Audio::getVolume(AudioGroup::Master) == doctest::Approx(0.25f));
		CHECK(Audio::getVolume(AudioGroup::Music) == doctest::Approx(0.5f));
		CHECK(Audio::getVolume(AudioGroup::Effects) == doctest::Approx(1.0f));
	}

	TEST_CASE_FIXTURE(AudioFixture, "3D: sağdaki sağdan duyulur, uzaklaştıkça azalır, Linear maxDistance'ta sessiz; 2D ses konumdan bağımsız") {
		Scene scene("Ses");
		createListener(scene);
		const Entity entity = scene.createEntity("Kaynak");
		AudioSource& source = entity.addComponent<AudioSource>();
		source.clip = tone(5.0f);
		source.spatial = true;
		source.minDistance = 1.0f;
		source.maxDistance = 50.0f;

		const auto levelsAt = [&](const Vector3& position) {
			entity.getTransform().position = position;
			step(scene, 3);	// kazanç yumuşatması otursun
			return measure(4800);
		};
		const Levels right = levelsAt({ 3.0f, 0.0f, 0.0f });
		CHECK(right.right > right.left * 1.5f);
		const Levels left = levelsAt({ -3.0f, 0.0f, 0.0f });
		CHECK(left.left > left.right * 1.5f);

		// Logarithmic: minDistance'ın iki katında yarı ses.
		const float near = levelsAt({ 0.0f, 0.0f, -1.0f }).sum();
		const float twice = levelsAt({ 0.0f, 0.0f, -2.0f }).sum();
		CHECK(near > 0.2f);
		CHECK(twice / near == doctest::Approx(0.5f).epsilon(0.08));

		entity.getComponent<AudioSource>()->rolloff = AudioRolloff::Linear;
		entity.getComponent<AudioSource>()->maxDistance = 10.0f;
		CHECK(levelsAt({ 0.0f, 0.0f, -10.0f }).sum() < 1.0e-3f);
		CHECK(levelsAt({ 0.0f, 0.0f, -5.5f }).sum() / near == doctest::Approx(0.5f).epsilon(0.1));

		// 2D: uzakta da tam ses, iki kanal eşit.
		entity.getComponent<AudioSource>()->spatial = false;
		const Levels flat = levelsAt({ 30.0f, 0.0f, 0.0f });
		CHECK(flat.sum() > 0.2f);
		CHECK(flat.left == doctest::Approx(flat.right).epsilon(0.02));
	}

	TEST_CASE_FIXTURE(AudioFixture, "dinleyici: AudioListener yoksa oyunu çizen kamera duyar; kulağın yönü önemli") {
		Scene scene("Ses");
		const Entity camera = scene.createEntity("Kamera");
		camera.addComponent<Camera>();
		const Entity entity = scene.createEntity("Kaynak");
		AudioSource& source = entity.addComponent<AudioSource>();
		source.clip = tone(5.0f);
		source.spatial = true;
		entity.getTransform().position = { 3.0f, 0.0f, 0.0f };
		step(scene, 3);
		const Levels facingForward = measure(4800);
		CHECK(facingForward.right > facingForward.left * 1.5f);
		// Kamera arkasını dönünce ses soldan gelir.
		camera.getTransform().rotation = Quaternion::euler(0.0f, 180.0f, 0.0f);
		step(scene, 3);
		const Levels turned = measure(4800);
		CHECK(turned.left > turned.right * 1.5f);
	}

	TEST_CASE_FIXTURE(AudioFixture, "döngüsüz ses biter; döngülü sürer; pause, resume, setTime, stop; editör duraklatması") {
		Scene scene("Ses");
		const Entity shortEntity = scene.createEntity("Kısa");
		shortEntity.addComponent<AudioSource>().clip = tone(0.1f);
		const Entity loopEntity = scene.createEntity("Döngü");
		AudioSource& looped = loopEntity.addComponent<AudioSource>();
		looped.clip = tone(0.1f, 330.0f);
		looped.loop = true;
		step(scene);
		CHECK(voiceCount(scene) == 2);
		step(scene, 20);
		CHECK_FALSE(shortEntity.getComponent<AudioSource>()->isPlaying());
		CHECK(loopEntity.getComponent<AudioSource>()->isPlaying());
		CHECK(voiceCount(scene) == 1);
		CHECK(measure(2400).sum() > 0.2f);
		loopEntity.getComponent<AudioSource>()->stop();
		step(scene);
		CHECK(voiceCount(scene) == 0);
		CHECK(measure(2400).sum() < 1.0e-4f);

		const Entity songEntity = scene.createEntity("Şarkı");
		AudioSource& song = songEntity.addComponent<AudioSource>();
		song.clip = tone(4.0f);
		step(scene, 30);	// 0.5 sn
		AudioSource* playing = songEntity.getComponent<AudioSource>();
		CHECK(playing->getTime() == doctest::Approx(0.5f).epsilon(0.1));
		playing->pause();
		CHECK_FALSE(playing->isPlaying());
		step(scene);
		const float pausedAt = playing->getTime();
		step(scene, 30);
		CHECK(playing->getTime() == doctest::Approx(pausedAt));
		CHECK(measure(2400).sum() < 1.0e-4f);
		playing->resume();
		step(scene, 30);
		CHECK(playing->getTime() > pausedAt + 0.3f);

		playing->setTime(2.0f);
		CHECK(playing->getTime() == doctest::Approx(2.0f));
		step(scene);
		CHECK(playing->getTime() == doctest::Approx(2.0f).epsilon(0.05));

		// Editörün duraklatması: sesler olduğu yerde bekler.
		AudioEngine::setGamePaused(true);
		step(scene);
		const float frozen = playing->getTime();
		step(scene, 20);
		CHECK(playing->getTime() == doctest::Approx(frozen));
		CHECK(measure(2400).sum() < 1.0e-4f);
		CHECK(playing->isPlaying());
		AudioEngine::setGamePaused(false);
		step(scene, 20);
		CHECK(playing->getTime() > frozen + 0.2f);

		playing->stop();
		CHECK(playing->getTime() == 0.0f);
		step(scene);
		CHECK_FALSE(playing->isPlaying());
		CHECK(measure(2400).sum() < 1.0e-4f);
	}

	TEST_CASE_FIXTURE(AudioFixture, "playOneShot üst üste çalar; stop ve silme keser; playClipAtPoint nesne silinse de sürer") {
		Scene scene("Ses");
		createListener(scene);
		const Entity entity = scene.createEntity("Silah");
		entity.addComponent<AudioSource>().playOnStart = false;
		const AudioClip shot = tone(1.0f);
		step(scene);
		entity.getComponent<AudioSource>()->playOneShot(shot);
		entity.getComponent<AudioSource>()->playOneShot(shot, 0.5f);
		step(scene);
		CHECK(voiceCount(scene) == 2);
		CHECK_FALSE(entity.getComponent<AudioSource>()->isPlaying());	// one-shot'lar sayılmaz
		CHECK(measure(2400).sum() > 0.2f);
		entity.getComponent<AudioSource>()->stop();
		step(scene);
		CHECK(voiceCount(scene) == 0);

		entity.getComponent<AudioSource>()->playOneShot(shot);
		step(scene);
		CHECK(voiceCount(scene) == 1);
		scene.destroy(entity);
		step(scene);
		CHECK(voiceCount(scene) == 0);
		CHECK(measure(2400).sum() < 1.0e-4f);

		// Oyun dışında (kapsam yok) bir şey yapmaz.
		Audio::playClipAtPoint(shot, Vector3::zero);
		{
			const AudioWorld::CurrentScope scope(SceneHost::getAudio(scene));
			Audio::playClipAtPoint(shot, { 0.0f, 0.0f, -1.0f });
		}
		step(scene);
		CHECK(voiceCount(scene) == 1);
		CHECK(measure(2400).sum() > 0.1f);
		step(scene, 70);
		CHECK(voiceCount(scene) == 0);
	}

	TEST_CASE_FIXTURE(AudioFixture, "nesne pasifleşince ses durur, etkinleşince playOnStart yeniden; çalarken clip değişince durur; kopya baştan") {
		Scene scene("Ses");
		const Entity parent = scene.createEntity("Kök");
		const Entity entity = scene.createEntity("Kaynak", parent);
		entity.addComponent<AudioSource>().clip = tone(5.0f);
		step(scene);
		CHECK(entity.getComponent<AudioSource>()->isPlaying());
		parent.setActive(false);
		step(scene);
		CHECK_FALSE(entity.getComponent<AudioSource>()->isPlaying());
		CHECK(voiceCount(scene) == 0);
		parent.setActive(true);
		step(scene);
		CHECK(entity.getComponent<AudioSource>()->isPlaying());
		CHECK(voiceCount(scene) == 1);

		// Kopyanın durumu kopyalanmaz (Play ve instantiate baştan başlar).
		const Entity copy = scene.instantiate(entity);
		CHECK_FALSE(copy.getComponent<AudioSource>()->isPlaying());
		step(scene);
		CHECK(copy.getComponent<AudioSource>()->isPlaying());
		CHECK(voiceCount(scene) == 2);

		entity.getComponent<AudioSource>()->clip = tone(5.0f, 880.0f);
		step(scene);
		CHECK_FALSE(entity.getComponent<AudioSource>()->isPlaying());
		entity.getComponent<AudioSource>()->play();
		step(scene);
		CHECK(entity.getComponent<AudioSource>()->isPlaying());

		// Bulunamayan clip: çalmadan biter (bir kez uyarı).
		entity.getComponent<AudioSource>()->clip = AudioClip(UUID());
		entity.getComponent<AudioSource>()->play();
		step(scene);
		CHECK_FALSE(entity.getComponent<AudioSource>()->isPlaying());
	}

	TEST_CASE("dosyadan: yüklenene kadar bekler; import ayarı .meta'da; ayar değişince yeniden yüklenir") {
		AudioEngine::Config config;
		config.mode = AudioEngine::Mode::Manual;
		config.sampleRate = SampleRate;
		REQUIRE(AudioEngine::initialize(config));
		const std::filesystem::path root = std::filesystem::temp_directory_path() / "catalyst-audio-tests";
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
		{
			EditorAssetManager assets{ nullptr, nullptr };
			AssetManager* previous = AssetManager::getCurrent();
			std::filesystem::create_directories(root / PathText::fromUtf8("Sesler"));
			const std::filesystem::path file = root / PathText::fromUtf8("Sesler/Çınlama.wav");
			std::ofstream(file, std::ios::binary) << makeWav(sine(0.5f, 440.0f, 22050, 0.5f), 22050);
			assets.openProject(root, {});
			AssetManager::setCurrent(&assets);

			const AudioClip clip = AudioClip::load("Sesler/Çınlama.wav");
			REQUIRE(clip.isValid());
			CHECK(clip.getName() == "Çınlama.wav");
			{
				std::ifstream meta(root / PathText::fromUtf8("Sesler/Çınlama.wav.meta"));
				const std::string text((std::istreambuf_iterator<char>(meta)), std::istreambuf_iterator<char>());
				CHECK(text.find("loadType: Auto") != std::string::npos);
				CHECK(text.find("type: AudioClip") != std::string::npos);
			}
			{
				Scene scene("Ses");
				const Entity entity = scene.createEntity("Kaynak");
				entity.addComponent<AudioSource>().clip = clip;
				AudioFixture::step(scene);
				// Yükleniyor: istek bekler (çalıyor sayılır), ses henüz yok.
				CHECK(entity.getComponent<AudioSource>()->isPlaying());
				CHECK(voiceCount(scene) == 0);
				assets.update();
				AudioFixture::step(scene);
				CHECK(voiceCount(scene) == 1);
				CHECK(measure(2400).sum() > 0.2f);
				CHECK(clip.getLength() == doctest::Approx(0.5f));
			}
			CHECK_FALSE(assets.getAudioClip(clip.getID())->compressed);

			// Import ayarı: .meta'ya yazılır, ses yeniden yüklenir.
			AssetMetadata* metadata = assets.getRegistry().getMutable(clip.getID());
			metadata->audio.loadType = AudioLoadType::Compressed;
			REQUIRE(assets.getRegistry().writeMeta(*metadata));
			const FileChange change{ FileChange::Action::Modified, root / PathText::fromUtf8("Sesler/Çınlama.wav.meta"), {} };
			assets.onFilesChanged(std::span(&change, 1));
			assets.waitForLoads();
			CHECK(assets.getAudioClip(clip.getID())->compressed);
			CHECK(assets.getAudioClip(clip.getID())->getLength() == doctest::Approx(0.5f));

			// Sıkıştırılmış ses de çalar.
			Scene scene("Ses");
			scene.createEntity("Kaynak").addComponent<AudioSource>().clip = clip;
			AudioFixture::step(scene);
			CHECK(voiceCount(scene) == 1);
			CHECK(measure(2400).sum() > 0.2f);
			AssetManager::setCurrent(previous);
		}
		AudioEngine::shutdown();
		std::filesystem::remove_all(root, ec);
	}

	TEST_CASE_FIXTURE(AudioFixture, "sahne dosyası: AudioSource alanları, AudioListener ve script'teki AudioClip alanı gidip gelir") {
		Reflection::reflectBehaviour<Jukebox>()
			.field("song", &Jukebox::song)
			.field("volume", &Jukebox::volume);
		const Reflection::TypeInfo* type = Reflection::findType(Catalyst::Detail::behaviourTypeOf<Jukebox>().name);
		REQUIRE(type != nullptr);
		CHECK(type->fields[0].kind == Reflection::FieldKind::AudioClip);

		const AudioClip clip = tone(1.0f);
		Scene scene("Ses");
		const Entity entity = scene.createEntity("Kaynak");
		AudioSource& source = entity.addComponent<AudioSource>();
		source.clip = clip;
		source.group = AudioGroup::Music;
		source.volume = 0.25f;
		source.pitch = 1.5f;
		source.loop = true;
		source.spatial = true;
		source.maxDistance = 12.0f;
		source.rolloff = AudioRolloff::Linear;
		entity.addComponent<AudioListener>();
		entity.addComponent<Jukebox>().song = clip;

		const std::string text = SceneSerializer::serialize(scene);
		CHECK(text.find("AudioListener") != std::string::npos);
		Scene loaded("Yüklenen");
		REQUIRE(SceneSerializer::deserialize(loaded, text));
		const Entity read = loaded.findByName("Kaynak");
		REQUIRE(read);
		const AudioSource* readSource = read.getComponent<AudioSource>();
		REQUIRE(readSource);
		CHECK(readSource->clip == clip);
		CHECK(readSource->group == AudioGroup::Music);
		CHECK(readSource->volume == doctest::Approx(0.25f));
		CHECK(readSource->pitch == doctest::Approx(1.5f));
		CHECK(readSource->loop);
		CHECK(readSource->spatial);
		CHECK(readSource->maxDistance == doctest::Approx(12.0f));
		CHECK(readSource->rolloff == AudioRolloff::Linear);
		CHECK(read.hasComponent<AudioListener>());
		REQUIRE(read.getComponent<Jukebox>());
		CHECK(read.getComponent<Jukebox>()->song == clip);
	}

	TEST_CASE("ses ayarları dosyası gidip gelir; seviyeler 0..1'e sınırlanır") {
		AudioSettings settings;
		settings.masterVolume = 0.8f;
		settings.musicVolume = 0.3f;
		settings.effectsVolume = 0.6f;
		const std::optional<AudioSettings> read = AudioSettings::deserialize(AudioSettings::serialize(settings));
		REQUIRE(read);
		CHECK(*read == settings);
		const std::optional<AudioSettings> clamped = AudioSettings::deserialize("masterVolume: 4\nmusicVolume: -1\n");
		REQUIRE(clamped);
		CHECK(clamped->masterVolume == 1.0f);
		CHECK(clamped->musicVolume == 0.0f);
		CHECK(clamped->effectsVolume == 1.0f);
		CHECK_FALSE(AudioSettings::deserialize("- liste"));
	}
}
