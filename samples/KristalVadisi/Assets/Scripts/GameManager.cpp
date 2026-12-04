#include "GameManager.h"
#include "CameraRig.h"
#include "Hud.h"
#include "MainMenu.h"
#include "PlayerController.h"
#include "ResultScreen.h"
#include "ScreenFader.h"

#include <format>

namespace {
	bool clicked(Entity button) {
		const UIButton* component = button ? button.getComponent<UIButton>() : nullptr;
		return component && component->wasClicked();
	}

	template<typename T>
	T* behaviourOf(Entity entity) {
		return entity ? entity.getComponent<T>() : nullptr;
	}

	void setVisible(Entity entity, bool visible) {
		if (entity)
			entity.setActive(visible);
	}

	const Color Gold{ 1.0f, 0.84f, 0.3f, 1.0f };
	const Color Green{ 0.55f, 1.0f, 0.55f, 1.0f };
	const Color Red{ 1.0f, 0.45f, 0.38f, 1.0f };
}

GameManager* GameManager::find(Scene& scene) {
	const std::vector<Entity> found = scene.findEntitiesWith<GameManager>();
	return found.empty() ? nullptr : found.front().getComponent<GameManager>();
}

void GameManager::onStart() {
	if (const AudioSource* source = music ? music.getComponent<AudioSource>() : nullptr)
		m_musicVolume = source->volume;
	enterMenu();
}

void GameManager::onUpdate(Timestep ts) {
	ScreenFader* screenFader = behaviourOf<ScreenFader>(fader);
	const bool busy = screenFader && screenFader->isBusy();
	switch (m_state) {
	case State::Menu:
		if (clicked(playButton) && !busy)
			startGame();
		break;
	case State::Playing: {
		if (Input::isActionDown("Pause")) {
			pause();
			break;
		}
		m_timeLeft -= ts;
		if (Hud* display = behaviourOf<Hud>(hud))
			display->setTime(m_timeLeft);
		const int second = static_cast<int>(Mathf::ceil(m_timeLeft));
		if (second <= 10 && second != m_lastTick && second > 0)
			playSound(tickSound, 0.7f);	// son 10 saniye: tik tak
		m_lastTick = second;
		if (m_timeLeft <= 0.0f) {
			m_timeLeft = 0.0f;
			finish(false, "SÜRE DOLDU", "Kristallerin hepsini toplayamadın. Bir daha dene!");
		}
		// Bir şekilde dünyanın dışına düştüyse (güvenlik)
		else if (player && player.getTransform().position.y < -60.0f) {
			playerFell();
		}
		break;
	}
	case State::Paused:
		if ((Input::isActionDown("Pause") || clicked(resumeButton)) && !busy)
			resume();
		else if (clicked(restartButton) && !busy)
			startGame();
		else if (clicked(pauseMenuButton) && !busy && screenFader)
			screenFader->fadeThrough([this] { enterMenu(); });
		break;
	case State::Finished:
		if (m_resultDelay > 0.0f) {
			m_resultDelay -= Time::getUnscaledDeltaTime();
			if (m_resultDelay <= 0.0f)
				showResult();
		}
		else if (clicked(againButton) && !busy) {
			startGame();
		}
		else if (clicked(resultMenuButton) && !busy && screenFader) {
			screenFader->fadeThrough([this] { enterMenu(); });
		}
		break;
	}
}

// --- Olaylar (diğer script'ler çağırır) ---

void GameManager::collectCrystal(const Vector3&) {
	if (m_state != State::Playing)
		return;
	++m_collected;
	if (Hud* display = behaviourOf<Hud>(hud)) {
		display->setCrystals(m_collected, totalCrystals());
		if (m_collected == 1)
			display->showToast(std::format("Harika! Adada {} kristal daha var.", totalCrystals() - 1));
		else if (m_collected == totalCrystals() - 1)
			display->showToast("Son bir kristal kaldı!");
	}
	if (m_collected >= totalCrystals())
		finish(true, "TEBRİKLER!", "Vadideki bütün kristalleri topladın.");
}

void GameManager::reachCheckpoint(const Vector3& position, float yawDegrees) {
	if (m_state != State::Playing)
		return;
	m_respawnPoint = position;
	m_respawnYaw = yawDegrees;
	playSound(checkpointSound);
	if (Hud* display = behaviourOf<Hud>(hud))
		display->showBanner("KONTROL NOKTASI", Green, 1.4f);
}

void GameManager::damagePlayer(const Vector3& from) {
	PlayerController* controller = behaviourOf<PlayerController>(player);
	if (m_state != State::Playing || !controller || controller->isInvulnerable())
		return;
	controller->knockback(from);
	playSound(hurtSound);
	loseHeart();
}

void GameManager::playerFell() {
	PlayerController* controller = behaviourOf<PlayerController>(player);
	if (!controller)
		return;
	if (m_state != State::Playing) {
		controller->teleport(m_respawnPoint, m_respawnYaw);
		return;
	}
	playSound(fallSound);
	if (!loseHeart())
		return;
	controller->controlsEnabled = false;
	const auto respawn = [this] {
		if (PlayerController* p = behaviourOf<PlayerController>(player)) {
			p->teleport(m_respawnPoint, m_respawnYaw);
			p->controlsEnabled = m_state == State::Playing;
		}
		if (CameraRig* rig = behaviourOf<CameraRig>(cameraRig)) {
			rig->setYaw(m_respawnYaw + 180.0f);
			rig->setMenuMode(false);
		}
	};
	if (ScreenFader* screenFader = behaviourOf<ScreenFader>(fader))
		screenFader->fadeThrough(respawn);
	else
		respawn();
}

void GameManager::showHint(const std::string& text) {
	if (Hud* display = behaviourOf<Hud>(hud))
		display->showToast(text, 4.5f);
}

// --- Akış ---

void GameManager::enterMenu() {
	m_state = State::Menu;
	Time::setTimeScale(1.0f);
	setVisible(mainMenu, true);
	setVisible(hud, false);
	setVisible(pauseMenu, false);
	setVisible(resultScreen, false);
	if (MainMenu* menu = behaviourOf<MainMenu>(mainMenu))
		menu->showMain();
	resetLevel();
	if (PlayerController* controller = behaviourOf<PlayerController>(player))
		controller->controlsEnabled = false;
	if (CameraRig* rig = behaviourOf<CameraRig>(cameraRig))
		rig->setMenuMode(true);
	duckMusic(false);
}

void GameManager::startGame() {
	if (ScreenFader* screenFader = behaviourOf<ScreenFader>(fader))
		screenFader->fadeThrough([this] { beginRun(); });
	else
		beginRun();
}

// Ekran karanlıkken: her şey baştan, oyun başlar.
void GameManager::beginRun() {
	Time::setTimeScale(1.0f);
	resetLevel();
	setVisible(mainMenu, false);
	setVisible(pauseMenu, false);
	setVisible(resultScreen, false);
	setVisible(hud, true);
	if (CameraRig* rig = behaviourOf<CameraRig>(cameraRig)) {
		rig->setMenuMode(false);
		rig->setYaw(spawnYaw + 180.0f);	// oyuncunun arkasından
	}
	if (PlayerController* controller = behaviourOf<PlayerController>(player))
		controller->controlsEnabled = true;
	m_state = State::Playing;
	duckMusic(false);
	if (Hud* display = behaviourOf<Hud>(hud)) {
		display->reset(totalCrystals(), maxHearts, m_timeLeft);
		display->showBanner("BAŞLA!", Gold);
		display->showToast(Input::isGamepadConnected(0)
			? "Sol çubuk: yürü   ·   A: zıpla   ·   Sol çubuğa bas: koş   ·   Sağ çubuk: kamera"
			: "WASD: yürü   ·   Boşluk: zıpla   ·   Shift: koş   ·   Sağ fare: kamera", 6.0f);
	}
}

void GameManager::resetLevel() {
	++m_run;
	m_collected = 0;
	m_hearts = maxHearts;
	m_timeLeft = timeLimit;
	m_lastTick = -1;
	m_resultDelay = -1.0f;
	m_respawnPoint = spawnPoint;
	m_respawnYaw = spawnYaw;
	for (Entity crystal : crystals)
		if (crystal)
			crystal.setActive(true);
	if (PlayerController* controller = behaviourOf<PlayerController>(player))
		controller->teleport(spawnPoint, spawnYaw);
}

void GameManager::pause() {
	m_state = State::Paused;
	Time::setTimeScale(0.0f);	// oyun zamanı durur: fizik, animasyonlar, onUpdate'lerin süresi 0
	if (PlayerController* controller = behaviourOf<PlayerController>(player))
		controller->controlsEnabled = false;
	setVisible(pauseMenu, true);
	if (UIText* info = pauseInfo ? pauseInfo.getComponent<UIText>() : nullptr) {
		const int seconds = static_cast<int>(Mathf::ceil(m_timeLeft));
		info->text = std::format("Kristal {} / {}     Kalan süre {}:{:02}", m_collected, totalCrystals(), seconds / 60, seconds % 60);
	}
	duckMusic(true);
}

void GameManager::resume() {
	m_state = State::Playing;
	Time::setTimeScale(1.0f);
	setVisible(pauseMenu, false);
	if (PlayerController* controller = behaviourOf<PlayerController>(player))
		controller->controlsEnabled = true;
	duckMusic(false);
}

bool GameManager::loseHeart() {
	m_hearts = m_hearts > 0 ? m_hearts - 1 : 0;
	if (Hud* display = behaviourOf<Hud>(hud))
		display->setHearts(m_hearts);
	if (m_hearts > 0)
		return true;
	finish(false, "CANIN BİTTİ", "Dönen kütüğe ve uçurumlara dikkat et!");
	return false;
}

void GameManager::finish(bool won, const std::string& heading, const std::string& message) {
	m_state = State::Finished;
	m_won = won;
	m_resultHeading = heading;
	m_resultMessage = message;
	m_resultDelay = 1.2f;	// önce oyunun içinde kısa bir an
	if (PlayerController* controller = behaviourOf<PlayerController>(player))
		controller->controlsEnabled = false;
	playSound(won ? winSound : loseSound);
	if (Hud* display = behaviourOf<Hud>(hud))
		display->showBanner(heading, won ? Gold : Red, 1.3f);
	duckMusic(true);
}

void GameManager::showResult() {
	setVisible(hud, false);
	GameResult result;
	result.won = m_won;
	result.crystals = m_collected;
	result.totalCrystals = totalCrystals();
	result.timeLeft = m_timeLeft;
	result.hearts = m_hearts;
	result.maxHearts = maxHearts;
	result.score = m_collected * pointsPerCrystal;
	if (m_won) {
		result.score += static_cast<int>(Mathf::ceil(m_timeLeft)) * pointsPerSecond + m_hearts * pointsPerHeart;
		result.stars = 1 + (m_timeLeft >= 60.0f ? 1 : 0) + (m_hearts == maxHearts ? 1 : 0);
	}
	if (ResultScreen* screen = behaviourOf<ResultScreen>(resultScreen))
		screen->show(m_resultHeading, m_resultMessage, result);
	else
		setVisible(resultScreen, true);
	Debug::log("Oyun bitti: {} kristal, puan {}, {} yıldız", m_collected, result.score, result.stars);
}

void GameManager::playSound(const AudioClip& clip, float volume) {
	if (AudioSource* source = uiAudio ? uiAudio.getComponent<AudioSource>() : nullptr)
		source->playOneShot(clip, volume);
}

void GameManager::duckMusic(bool duck) {
	if (AudioSource* source = music ? music.getComponent<AudioSource>() : nullptr)
		source->volume = duck ? m_musicVolume * 0.35f : m_musicVolume;
}
