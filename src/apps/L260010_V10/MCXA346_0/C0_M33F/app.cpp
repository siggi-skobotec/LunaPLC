/* SPDX-License-Identifier: Apache-2.0 */

#include <algorithm>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <new>

#include "config/luna_project_ids.hpp"
#include "luna_os/cLuna.hpp"
#include "luna_os/cLunaFatal.hpp"
#include "luna_os/driver/device/bq32000/cBq32000.hpp"
#include "luna_os/driver/device/neopixel/cNeoPixelStrip.hpp"
#include "luna_os/driver/mcu/shared/cSharedMemory.hpp"
#include "luna_os/driver/zephyr/cLunaLogBackend.hpp"
#include "word_display.hpp"
#include "matrix_output.hpp"
#include "pipeline.hpp"
#include <cstdio>

namespace
{
using namespace nsLunaPLC;

constexpr size_t stripLength = DT_PROP(DT_NODELABEL(neopixel_strip), chain_length);
constexpr uint32_t stripMaxCurrentMa = 9000;
constexpr uint32_t pixelCurrentMa = 20;
constexpr int stripWorkerPriority = 5;
constexpr uint32_t frameIntervalMs = 20;
struct sDisplayRuntime {
    nsWordClock::cWordDisplay display;
    nsWordClock::cPipeline pipeline;
};
static_assert(sizeof(sDisplayRuntime) + 2048 <= CONFIG_LUNA_LOCAL_USER_MEMORY_SIZE);
constexpr uint32_t displaySnapshotIntervalMs = 1000;
constexpr auto displayProcess = static_cast<nsMonitor::ecLunaMonitorProcessId>(0x81);
constexpr uint16_t simulationOff = nsWordClock::cSimulation::off;
constexpr int noModeRequest = -1;
// One mailbox keeps rapid changes ordered. The latest request wins.
constexpr int startTest = -2, stopTest = -3, controlBase = 65536;
static_assert(IS_ENABLED(CONFIG_SPI_NXP_LPSPI_DMA), "The NeoPixel strip requires LPSPI DMA");
static_assert(stripLength == nsWordClock::pixelCount, "The complete matrix needs 450 LEDs");
K_THREAD_STACK_DEFINE(stripStack, 1536);

class cWordClock final : public cvCycleCallback, public nsMonitor::vLunaMonitorService
{
public:
	cWordClock() : cvCycleCallback(ecSchedulerTaskId::l260010_application) {}

	void setup(cLuna& luna)
	{
		luna_ = &luna;
		if (!gpio_is_ready_dt(&led_) || gpio_pin_configure_dt(&led_, GPIO_OUTPUT_INACTIVE) < 0)
		{
			luna.handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			                         "Word clock debug LED setup failed", 0, 0);
			return;
		}
		if (!setupStrip())
		{
			luna.handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			                         "Word clock NeoPixel setup failed", 0, 0);
			return;
		}

		auto* recall = luna.scheduleManager.createEntry(ecTaskQueue::processing, this, 50U, 1U);
		if (recall != nullptr)
		{
			recall->main_program_only = true;
		}
		auto* fast = luna.scheduleManager.createEntry(ecTaskQueue::fast_run, this, 50U, 2U);
		if (fast)
		{
			fast->main_program_only = true;
		}
	}

	nsMonitor::ecLunaMonitorProcessId processId() const noexcept override { return displayProcess; }
	nsMonitor::sLunaMonitorServiceCapabilities capabilities() const noexcept override
	{
		return {static_cast<uint8_t>(nsMonitor::ecLunaMonitorCapability::snapshots) |
		        static_cast<uint8_t>(nsMonitor::ecLunaMonitorCapability::mutation)};
	}
	void setTargetSession(uint32_t session) noexcept { targetSession_ = session; }
	void observeCalibration(const nsRTC::cBq32000* source) noexcept { calibratedRtc_ = source; }
	void handlePacket(const nsMonitor::sLunaMonitorPacketView& packet) noexcept override
	{
		if (packet.sub_id == 2 && packet.payload.size == 0)
		{
			snapshotRequested_.store(true, std::memory_order_relaxed);
		}
		if (packet.payload.size < 8 || packet.host_session_id == 0 ||
		    sys_get_le32(packet.payload.data) != targetSession_ ||
		    sys_get_le32(packet.payload.data + 4) != packet.host_session_id ||
		    !luna_->monitorManager().isClientInterested(displayProcess))
		{
			return;
		}
		if (packet.sub_id == 3 && packet.payload.size == 10)
		{
			const uint16_t minute = sys_get_le16(packet.payload.data + 8);
			if (minute < 1440 || minute == simulationOff)
			{
				modeRequest_.store(minute, std::memory_order_relaxed);
			}
		}
		if (packet.sub_id == 5 && packet.payload.size == 9 && packet.payload.data[8] <= 1)
		{
			modeRequest_.store(packet.payload.data[8] ? startTest : stopTest, std::memory_order_relaxed);
		}
		if (packet.sub_id == 7 && packet.payload.size == 9 &&
		    packet.payload.data[8] <= static_cast<uint8_t>(nsWordClock::ecPreview::rainbowWave))
		{
			modeRequest_.store(controlBase + packet.payload.data[8], std::memory_order_relaxed);
		}
	}
	void onTaskManagerCycle(ecTaskQueue queue, uint32_t) override
	{
		if (queue == ecTaskQueue::fast_run)
		{
			if (stripStarted_)
			{
				const auto now = luna_->ms();
				if (simulation_.active() && now % frameIntervalMs == 0)
					display_->select(simulation_.minute(now), nsWordClock::ecDisplayMode::simulation,
					                 simulation_.second(now));
				pipeline_->tick(now, *display_, output_,
				    []() -> uint32_t { return WORD_CLOCK_METRICS ? k_cycle_get_32() : 0; },
				    WORD_CLOCK_METRICS ? sys_clock_hw_cycles_per_sec()/1000 : 0);
			}
			return;
		}
		loop();
	}
	ecShutdownResult shutdown() noexcept
	{
		if (!setLed(false) || !strip_)
		{
			return ecShutdownResult::failed;
		}
		if (!blackoutRequested_)
		{
			pipeline_->suspend(output_);
			strip_->blackout();
			blackoutRequested_ = true;
		}
		strip_->reportErrors(*luna_);
		const auto state = strip_->outputState();
		if (state == nsNeoPixel::ecOutputState::pending)
		{
			return ecShutdownResult::in_progress;
		}
		return state == nsNeoPixel::ecOutputState::dark ? ecShutdownResult::complete : ecShutdownResult::failed;
	}
	bool maintainSafe() noexcept
	{
		return setLed(false) && strip_ && strip_->outputState() == nsNeoPixel::ecOutputState::dark;
	}

private:
	bool setupStrip() noexcept
	{
		constexpr uint32_t displayType = 0x57434C4BU;
		auto* storage = shared::allocateUserStorage("/word-clock/display", displayType,
		                                           sizeof(sDisplayRuntime));
		if (!storage)
		{
			return false;
		}
		auto* runtime = new (storage) sDisplayRuntime;
		display_ = &runtime->display;
		pipeline_ = &runtime->pipeline;
		const auto* device = DEVICE_DT_GET(DT_NODELABEL(neopixel_strip));
		return luna_->registerDevice("/dev/neopixel/0", strip_, device).succeeded() &&
		       strip_->book(stripMaxCurrentMa, stripBuffers_, stripStack,
		                    K_THREAD_STACK_SIZEOF(stripStack), stripWorkerPriority, pixelCurrentMa) &&
		       output_.setup(*strip_);
	}

	void updateDisplaySelection(uint64_t now) noexcept
	{
		if (simulation_.active() || now < nextSelectionMs_)
		{
			return;
		}
		nextSelectionMs_ = now + 250;
		int minute = nsWordClock::cWordDisplay::noTime;
		unsigned second = 0;
		if (const auto* rtc = luna_->rtc())
		{
			const auto& snapshot = rtc->snapshot();
			nsRTC::cDateTime local;
			if (snapshot.quality != nsRTC::ecQuality::uninitialized &&
			    nsRTC::fromTimestamp(snapshot.timestamp, snapshot.zone, local) == nsRTC::ecResult::ok)
			{
				minute = local.hour * 60 + local.minute;
				second = local.second;
			}
		}
		display_->select(minute, nsWordClock::ecDisplayMode::clock, second);
	}

	void applyModeRequest(uint64_t now) noexcept
	{
		const int request = modeRequest_.exchange(noModeRequest, std::memory_order_relaxed);
		auto& test = pipeline_->animations.test;
		if (request == noModeRequest || !stripStarted_ || test.commissioning()) return;
		if (request == startTest)
		{
			if (simulation_.active() || test.active()) return;
			pipeline_->suspend(output_);
			test.startRainbow();
			return;
		}
		if (request == stopTest)
		{
			if (!test.active()) return;
			pipeline_->suspend(output_);
			test.stop();
			nextSelectionMs_ = now;
			return;
		}
		if (request < controlBase)
		{
			if (test.active()) return;
			if (simulation_.preview(now) != nsWordClock::ecPreview::automatic)
				pipeline_->suspend(output_);
			simulation_.set(request, now);
			nextSelectionMs_ = now;
			if (auto* rtc = luna_->rtc()) rtc->setSynchronizationPaused(simulation_.active());
			return;
		}

		const auto choice = static_cast<nsWordClock::ecPreview>(request - controlBase);
		pipeline_->suspend(output_);
		test.stop();
		if (choice == nsWordClock::ecPreview::automatic)
		{
			simulation_.set(simulationOff, now);
		}
		else
		{
			const auto firstFrame = (now / frameIntervalMs + 1) * frameIntervalMs;
			simulation_.prepare(choice, now, firstFrame);
			pipeline_->animations.resume(choice);
		}
		nextSelectionMs_ = now;
		if (auto* rtc = luna_->rtc()) rtc->setSynchronizationPaused(simulation_.active());
	}

	void publishDisplay(uint64_t now) noexcept
	{
		if (now < nextSnapshotMs_ || !snapshotRequested_.exchange(false, std::memory_order_relaxed))
		{
			return;
		}
		nextSnapshotMs_ = now + displaySnapshotIntervalMs;
		if (pipeline_->animations.test.active())
		{
			std::fill_n(snapshotPayload_, sizeof(snapshotPayload_), 0);
		}
		else
		{
			pipeline_->animations.stable(snapshotPayload_);
		}
		(void)luna_->monitorManager().tryPublish(displayProcess, 1, {snapshotPayload_, sizeof(snapshotPayload_)});
		uint8_t status[2];
		sys_put_le16(simulation_.minute(now), status);
		(void)luna_->monitorManager().tryPublish(displayProcess, 4, {status, sizeof(status)});
		const auto phase = pipeline_->animations.test.phase();
		const auto testStatus = static_cast<uint8_t>(phase);
		(void)luna_->monitorManager().tryPublish(displayProcess, 6, {&testStatus, 1});
		auto effect = simulation_.preview(now);
		if (effect == nsWordClock::ecPreview::battle && pipeline_->animations.battleFallback())
			effect = nsWordClock::ecPreview::fade;
		const uint8_t preview[] = {static_cast<uint8_t>(effect),
		    simulation_.phase(now, pipeline_->animations.transitioning()), simulation_.second(now)};
		(void)luna_->monitorManager().tryPublish(displayProcess, 8, {preview, sizeof(preview)});
	}

	void reportCalibration(uint64_t now) noexcept
	{
		if (!calibratedRtc_ || now < nextCalibrationReport_) return;
		const auto& rtc = luna_->rtc()->snapshot();
		if (!rtc.last_source_ms || rtc.last_source_ms == reportedSource_) return;
		const auto cal = calibratedRtc_->calibration();
		char line[96];
		const int n = std::snprintf(line, sizeof(line),
		    "rtc BQ32000 CAL_CFG1 before=0x%02X after=0x%02X result=%u",
		    unsigned(cal.before), unsigned(cal.after), unsigned(cal.result));
		nextCalibrationReport_ = now + 1000;
		if (n > 0 && n < int(sizeof(line)) &&
		    luna_->monitorLoggingService().publishText(reinterpret_cast<const uint8_t*>(line), n) ==
		        nsMonitor::ecLunaMonitorTxResult::accepted)
			reportedSource_ = rtc.last_source_ms;
	}

	void reportPatrol() noexcept
	{
		auto& battle = pipeline_->animations.battle();
		if (!battle.takeNotice()) return;
		const auto& h = battle.hold();
		const auto* event = battle.event();
		const char* activity = !event ? "quiet" :
		    event->type == nsWordClock::cBattle::Activity::ground ? "ground" :
		    event->type == nsWordClock::cBattle::Activity::visit ? "visit" : "encounter";
		char line[128];
		const int n = std::snprintf(line, sizeof(line),
		    "patrol %s ms=%u drives=%u visits=%u meetings=%u slices=%u current=%s next=%u",
		    nsWordClock::cBattle::reason(h.state), h.available, h.ground, h.visits, h.encounters,
		    h.slices, activity, h.cursor < h.count ? h.events[h.cursor].start : 0U);
		if (n > 0 && n < int(sizeof(line)))
			(void)luna_->monitorLoggingService().publishText(
			    reinterpret_cast<const uint8_t*>(line), n);
	}

	void reportGraphics(uint64_t now) noexcept
	{
#if WORD_CLOCK_METRICS
		const auto& falling = pipeline_->animations.falling();
		if (falling.count() != lastFallingCount_) {
			lastFallingCount_ = falling.count();
			char line[80];
			const int n = std::snprintf(line, sizeof(line), "falling ms=%u theme=%s count=%u",
			    unsigned(now), falling.pieces() ? "blocks" : "digital", lastFallingCount_);
			if (n > 0 && n < int(sizeof(line)))
				(void)luna_->monitorLoggingService().publishText(
				    reinterpret_cast<const uint8_t*>(line), n);
		}
		if (now < nextReportMs_ || !pipeline_->stats.rendered) return;
		nextReportMs_ = now + 10000;
		auto report = [this](const char* format, auto... fields) {
			char line[128];
			const int size = std::snprintf(line, sizeof(line), format, fields...);
			if (size > 0 && size < int(sizeof(line)))
				(void)luna_->monitorLoggingService().publishText(
				    reinterpret_cast<const uint8_t*>(line), size);
		};
		const auto& p = pipeline_->stats;
		const auto tx = strip_->transfers();
		report("gfx ms=%u frames=%u sent=%u missed=%u late=%u dmaLate=%u replaced=%u pools=%u/%u", unsigned(now),
		        p.rendered, tx.completed, p.missed, p.late, tx.late, tx.replaced,
		        unsigned(pipeline_->animations.scene().peak()), unsigned(pipeline_->animations.particlePeak()));
		report("gfx cycles avg/max sim=%u/%u plan=%u/%u row=%u/%u frame=%u/%u",
		        p.simulation.average(), p.simulation.maximum, p.plan.average(), p.plan.maximum,
		        p.row.average(), p.row.maximum, p.frame.average(), p.frame.maximum);
		report("gfx spi us last/avg/max=%u/%u/%u", k_cyc_to_us_floor32(tx.last),
		        k_cyc_to_us_floor32(tx.completed ? tx.cycles/tx.completed : 0),
		        k_cyc_to_us_floor32(tx.maximum));
#endif
	}

	void loop()
	{
		strip_->reportErrors(*luna_);
		const uint64_t now = luna_->ms();
		applyModeRequest(now);
		const bool on = simulation_.active() ?
		                ((now % 1000U) * 6U / 1000U) % 2U != 0U : (now / 500U) % 2U != 0U;
		if (!setLed(on))
		{
			luna_->requestEmergencyStop();
			return;
		}

		updateDisplaySelection(now);
		publishDisplay(now);
		reportCalibration(now);
		reportGraphics(now);
		reportPatrol();
		const auto frame = now / frameIntervalMs;
		if (frame == previousFrame_)
		{
			return;
		}
		previousFrame_ = frame;
		const auto state = strip_->outputState();
		if (state == nsNeoPixel::ecOutputState::failed)
		{
			pipeline_->suspend(output_);
			stripStarted_ = false;
			strip_->blackout();
			return;
		}
		if (!stripStarted_ && state == nsNeoPixel::ecOutputState::dark)
		{
			// book() has transmitted and latched a full black strip. Start
			// the commissioning clock only when the rasterizer owns a slot.
			if (WORD_CLOCK_COMMISSIONING_START) pipeline_->animations.test.startup();
			stripStarted_ = true;
		}
	}

	bool setLed(bool on) noexcept
	{
		if (on != ledOn_ && gpio_pin_set_dt(&led_, on) < 0)
		{
			return false;
		}
		ledOn_ = on;
		return true;
	}

	const gpio_dt_spec led_ = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
	cLuna* luna_ = nullptr;
	nsWordClock::cPipeline* pipeline_ = nullptr;
	const nsRTC::cBq32000* calibratedRtc_ = nullptr;
	uint64_t nextCalibrationReport_ = 5000, reportedSource_ = 0;
	nsWordClock::cMatrixOutput output_;
	uint64_t nextReportMs_ = 10000;
	unsigned lastFallingCount_ = 0;
	nsWordClock::cWordDisplay* display_ = nullptr;
	nsNeoPixel::cNeoPixelStrip* strip_ = nullptr;
	nsNeoPixel::sStripBuffers<stripLength> stripBuffers_{};
	uint8_t snapshotPayload_[nsWordClock::cellCount * 2]{};
	uint32_t targetSession_ = 0;
	std::atomic<bool> snapshotRequested_{false};
	std::atomic<int> modeRequest_{noModeRequest};
	nsWordClock::cSimulation simulation_;
	uint64_t nextSelectionMs_ = 0;
	uint64_t nextSnapshotMs_ = 0;
	uint64_t previousFrame_ = 0;
	bool stripStarted_ = false;
	bool ledOn_ = false;
	bool blackoutRequested_ = false;
};

class cWordClockLuna final : public cLuna
{
	ecShutdownResult Shutdown() noexcept override
	{
		return clock_.shutdown();
	}
	ecShutdownResult EmergencyStop() noexcept override { return Shutdown(); }
	bool MaintainSafe() noexcept override { return clock_.maintainSafe(); }

	void board_setup() override
	{
		scheduleManager.config_mcu(DEVICE_DT_GET(DT_ALIAS(lunaplc_1khztimer)),
		                          ecTimerMode::PERIODIC_RELOAD);
		clock_.setup(*this);
		setupRtc();
		if (!setupMonitor() || registerMonitorService(clock_) != nsMonitor::ecLunaMonitorRegistrationResult::ok)
		{
			handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			                    "Word clock UART monitor setup failed", 0, 0);
		}
	}

	void setupRtc()
	{
		nsRTC::cBq32000* source = nullptr;
		const i2c_dt_spec bus = I2C_DT_SPEC_GET(DT_NODELABEL(bq32000));
		// This crystal lost 25 s in 287888 s. S=1 adds one part in 245760
		// per step. Do not copy this trim to other boards running this image.
		static constexpr uint8_t calibratedUnit[] = {
		    0x6D,0x8D,0xCF,0xBB,0x3D,0x1F,0xF9,0xA3,0xC3,0x58,0x5F,0x2F,0x73,0x2A,0xB2,0x98};
		uint8_t uid[sizeof(calibratedUnit)]{};
		const bool matched = mcu().uniqueId(uid, sizeof(uid)) == sizeof(uid) &&
		                     std::equal(uid, uid + sizeof(uid), calibratedUnit);
		constexpr int steps = (25 * 245760 + 287888 / 2) / 287888;
		const nsRTC::cBq32000::Calibration trim{matched, steps};
		if (registerUserDevice("/dev/rtc/0", source, bus, trim).succeeded() && rtc() &&
		    rtc()->bind(source, nullptr, nsRTC::ecTimeZone::Europe_Berlin) == nsRTC::ecResult::ok)
		{
			if (matched) clock_.observeCalibration(source);
			rtcReady_ = true;
		}
		else
		{
			handleSystemMessage(ecSystemMessageCode::realtime_clock_invalid_error,
			                    "BQ32000 setup failed", 0, 0);
		}
	}

	bool setupMonitor()
	{
		nsCommunicationBuffer::cUART* uart = nullptr;
		const auto registration = registerDevice("/dev/uart/0", uart,
		                                         DEVICE_DT_GET(DT_NODELABEL(lpuart0)), 0U);
		if (!registration.succeeded() || uart->book({115200U, 1024U, 4096U, true}, nullptr) !=
		                                  nsCommunicationBuffer::ecUARTResult::ok)
		{
			return false;
		}

		nsMonitor::sLunaMonitorSystemSetup setup{};
		setup.identity = {nsLunaProjectIdentity::l260010_word_clock, "Lüttgens Geschenk",
		                  __DATE__ " " __TIME__, "0.1.0"};
		setup.target_session_id = k_cycle_get_32() ^
		    (retainedFatalSnapshot().boot_sequence * 0x9E3779B9U);
		if (setup.target_session_id == 0U)
		{
			setup.target_session_id = 1U;
		}
		clock_.setTargetSession(setup.target_session_id);
		setup.memory_provider = [](void*) noexcept -> nsMonitor::sLunaMonitorMemorySnapshot {
			const auto ram = platformMcu().heapSnapshot();
			return {ram.valid, ram.free_bytes, ram.total_bytes};
		};
		setup.resource_context = this;
		setup.resource_provider = [](void* context) noexcept -> nsMonitor::sLunaMonitorResources {
			return {1U, static_cast<uint16_t>(static_cast<cWordClockLuna*>(context)->rtcReady_), 0U};
		};
		return configureMonitor(*uart, {}, setup) && nsLogging::attach(monitorLoggingService(), *uart);
	}

	cWordClock clock_;
	bool rtcReady_ = false;
};

cWordClockLuna app;
}

int main()
{
	app.start();
	k_oops();
	return 0;
}
