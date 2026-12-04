#pragma once
#include <Catalyst/Script.h>
#include <string>
#include <vector>
using namespace Catalyst;

// Oyunun kuralları ve akışı: ana menü -> oyun -> (duraklatma) -> sonuç ekranı.
// Kristalleri sayar, süreyi ve canları tutar, düşen oyuncuyu son kontrol noktasına getirir, ekranları açıp kapatır.
// Diğer script'ler olayları buraya bildirir:
//
//   if (GameManager* game = GameManager::find(getScene()))
//       game->collectCrystal(getTransform().position);
//
// Fonksiyonların gövdeleri GameManager.cpp'de (uzun olduğu için; diğer script'leri orada include eder).
class GameManager : public Behaviour {
public:
	CATALYST_MIN(10)
	CATALYST_TOOLTIP("Oyunun süresi (saniye)")
	float timeLimit = 180.0f;
	CATALYST_RANGE(1, 5)
	int maxHearts = 3;
	int pointsPerCrystal = 100;
	CATALYST_TOOLTIP("Kazanınca kalan her saniye için")
	int pointsPerSecond = 5;
	CATALYST_TOOLTIP("Kazanınca kalan her can için")
	int pointsPerHeart = 250;
	std::vector<Entity> crystals;

	// Oyuncu ve kamera
	Entity player;
	Entity cameraRig;
	Vector3 spawnPoint;
	CATALYST_TOOLTIP("Oyuncunun başlangıçta baktığı yön (derece; 180: -Z)")
	float spawnYaw = 180.0f;

	// Ekranlar
	Entity mainMenu;
	Entity hud;
	Entity pauseMenu;
	Entity pauseInfo;		// duraklatma penceresindeki durum yazısı
	Entity resultScreen;
	Entity fader;

	// Butonlar
	Entity playButton;
	Entity resumeButton;
	Entity restartButton;
	Entity pauseMenuButton;
	Entity againButton;
	Entity resultMenuButton;

	// Sesler
	Entity music;			// müziği çalan AudioSource
	Entity uiAudio;			// arayüz ve oyun olaylarının sesleri
	AudioClip hurtSound;
	AudioClip fallSound;
	AudioClip checkpointSound;
	AudioClip winSound;
	AudioClip loseSound;
	AudioClip tickSound;

	// Sahnedeki oyun yöneticisi (yoksa nullptr).
	static GameManager* find(Scene& scene);

	bool isPlaying() const { return m_state == State::Playing; }
	// Her yeni oyunda artar (kontrol noktaları ve ipuçları sıfırlanmak için bakar).
	int getRun() const { return m_run; }
	int getCollected() const { return m_collected; }
	float getTimeLeft() const { return m_timeLeft; }

	void collectCrystal(const Vector3& position);
	void reachCheckpoint(const Vector3& position, float yawDegrees);
	void damagePlayer(const Vector3& from);
	void playerFell();
	void showHint(const std::string& text);

	void onStart() override;
	void onUpdate(Timestep ts) override;

private:
	enum class State { Menu, Playing, Paused, Finished };

	void enterMenu();
	void startGame();
	void beginRun();
	void resetLevel();
	void pause();
	void resume();
	void finish(bool won, const std::string& heading, const std::string& message);
	bool loseHeart();
	void showResult();
	void playSound(const AudioClip& clip, float volume = 1.0f);
	void duckMusic(bool duck);
	int totalCrystals() const { return static_cast<int>(crystals.size()); }

	State m_state = State::Menu;
	int m_run = 0;
	int m_collected = 0;
	int m_hearts = 3;
	float m_timeLeft = 0.0f;
	int m_lastTick = -1;
	Vector3 m_respawnPoint;
	float m_respawnYaw = 180.0f;
	float m_resultDelay = -1.0f;
	std::string m_resultHeading;
	std::string m_resultMessage;
	bool m_won = false;
	float m_musicVolume = 1.0f;
};
