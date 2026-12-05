import os
import time
import arcade
import numpy as np
from scipy.spatial import cKDTree
from src.f1_data import FPS
from src.ui_components import (
    LeaderboardComponent, 
    WeatherComponent, 
    LegendComponent, 
    DriverInfoComponent, 
    RaceProgressBarComponent,
    RaceControlsComponent,
    ControlsPopupComponent,
    SessionInfoComponent,
    DriversChampionshipOverlay,
    ConstructorsChampionshipOverlay,
    extract_race_events,
    build_track_from_example_lap,
    draw_finish_line
)
from src.tyre_degradation_integration import TyreDegradationIntegrator
from src.services.stream import TelemetryStreamServer


SCREEN_WIDTH = 1280
SCREEN_HEIGHT = 720
SCREEN_TITLE = "F1 Race Replay"
PLAYBACK_SPEEDS = [0.1, 0.2, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0, 256.0]

class F1RaceReplayWindow(arcade.Window):
    def __init__(self, frames, track_statuses, example_lap, drivers, title,
                 playback_speed=1.0, driver_colors=None, team_colors=None, circuit_rotation=0.0,
                 left_ui_margin=340, right_ui_margin=260, total_laps=None, visible_hud=True,
                 session_info=None, session=None, enable_telemetry=False, live_driver_standings=None, current_driver_standings=None, current_constructors_standings=None, live_constructors_standings=None,
                 race_control_messages=None):
        # Set resizable to True so the user can adjust mid-sim
        super().__init__(SCREEN_WIDTH, SCREEN_HEIGHT, title, resizable=True)
        self.maximize()

        self.telemetry_stream = None
        if enable_telemetry:
            try:
                self.telemetry_stream = TelemetryStreamServer()
                self.telemetry_stream.start()
                print("Telemetry stream server started on localhost:9999")
            except OSError as e:
                print(f"Failed to start telemetry server: {e}")
                print("Continuing without telemetry streaming...")
                self.telemetry_stream = None
            except Exception as e:
                print(f"Error starting telemetry server: {e}")
                self.telemetry_stream = None

        self.frames = frames
        self.current_driver_standings = current_driver_standings or {} # current championship standings at time of replay (for overlay)
        self.live_driver_standings = live_driver_standings or {} # live driver standings (for overlay)
        self.current_constructors_standings = current_constructors_standings or {} # current championship standings at time of replay (for overlay)
        self.live_constructors_standings = live_constructors_standings or {} # live constructor standings (for overlay)
        self.track_statuses = track_statuses
        self.race_control_messages = race_control_messages or []
        self.n_frames = len(frames)
        self.drivers = list(drivers)
        self.playback_speed = PLAYBACK_SPEEDS[PLAYBACK_SPEEDS.index(playback_speed)] if playback_speed in PLAYBACK_SPEEDS else 1.0
        self.driver_colors = driver_colors or {}
        self.team_colors = team_colors or {}
        self.frame_index = 0.0  # use float for fractional-frame accumulation
        self.paused = False
        self.total_laps = total_laps
        self.has_weather = any("weather" in frame for frame in frames) if frames else False

        # Pre-compute per-driver lap times from the full frame data.
        # This avoids playback-speed-dependent sampling errors when insight
        # windows try to derive lap times from the streamed frames.
        self._precomputed_lap_times = self._compute_lap_times(frames, session)
        self._precomputed_status_laps = self._compute_status_laps(frames, track_statuses)
        self.visible_hud = visible_hud # If it displays HUD or not (leaderboard, controls, weather, etc)
        self.session = session

        # Rotation (degrees) to apply to the whole circuit around its centre
        self.circuit_rotation = circuit_rotation
        self._rot_rad = float(np.deg2rad(self.circuit_rotation)) if self.circuit_rotation else 0.0
        self._cos_rot = float(np.cos(self._rot_rad))
        self._sin_rot = float(np.sin(self._rot_rad))
        self.finished_drivers = []
        self.left_ui_margin = left_ui_margin
        self.right_ui_margin = right_ui_margin
        self.toggle_drs_zones = True 
        self.show_driver_labels = False
        # UI components
        leaderboard_x = max(20, self.width - self.right_ui_margin + 12)
        self.leaderboard_comp = LeaderboardComponent(x=leaderboard_x, width=240, visible=visible_hud)
        self.weather_comp = WeatherComponent(left=20, top_offset=170, visible=visible_hud)
        self.legend_comp = LegendComponent(x=max(200, self.left_ui_margin - 320), visible=visible_hud)
        self.driver_info_comp = DriverInfoComponent(left=20, width=300)
        self.controls_popup_comp = ControlsPopupComponent()

        self.controls_popup_comp.set_size(380, 300) # width/height of the popup box
        self.controls_popup_comp.set_font_sizes(header_font_size=16, body_font_size=13) # adjust font sizes
        self.degradation_integrator = None
        if session is not None:
            try:
                print("Initializing tyre degradation model...")
                self.degradation_integrator = TyreDegradationIntegrator(session=session)
                
                # This computes curves once at startup (1-2 seconds)
                init_success = self.degradation_integrator.initialize_from_session()
                
                if init_success:
                    print("✓ Tyre degradation model initialized successfully")
                    # Link integrator to driver info component
                    self.driver_info_comp.degradation_integrator = self.degradation_integrator
                else:
                    print("✗ Tyre degradation model initialization failed")
                    self.degradation_integrator = None
            except Exception as e:
                print(f"✗ Tyre degradation initialization error: {e}")
                self.degradation_integrator = None
        else:
            print("Note: Session not provided, tyre degradation disabled")


        # Progress bar component with race event markers
        self.progress_bar_comp = RaceProgressBarComponent(
            left_margin=left_ui_margin,
            right_margin=right_ui_margin,
            bottom=30,
            height=24,
            marker_height=16
        )

        # Race control buttons component
        self.race_controls_comp = RaceControlsComponent(
            center_x=self.width // 2,
            center_y=100,
            visible = visible_hud
        )
        
        # Session info banner component
        self.session_info_comp = SessionInfoComponent(visible=visible_hud)
        self.circuit_length_m = session_info.get('circuit_length_m') if session_info else None
        if session_info:
            self.session_info_comp.set_info(
                event_name=session_info.get('event_name', ''),
                circuit_name=session_info.get('circuit_name', ''),
                country=session_info.get('country', ''),
                year=session_info.get('year'),
                round_num=session_info.get('round'),
                date=session_info.get('date', ''),
                total_laps=total_laps
            )

        self.drivers_champ_comp = DriversChampionshipOverlay(
            live_standings=self.live_driver_standings,
            current_driver_standings=self.current_driver_standings,
            driver_colors=self.driver_colors,
            x=40,
            y=550,
            visible=visible_hud
        )

        self.constructors_champ_comp = ConstructorsChampionshipOverlay(
            live_constructors_standings=self.live_constructors_standings,
            current_constructors_standings=self.current_constructors_standings,
            session=self.session,
            x=40,
            y=450,
            visible=visible_hud
        )

        self.is_rewinding = False
        self.is_forwarding = False
        self.was_paused_before_hold = False
        
        # Extract race events for the progress bar
        race_events = extract_race_events(frames, track_statuses, total_laps or 0)
        self.progress_bar_comp.set_race_data(
            total_frames=len(frames),
            total_laps=total_laps or 0,
            events=race_events
        )

        # Build track geometry (Raw World Coordinates)
        (self.plot_x_ref, self.plot_y_ref,
         self.x_inner, self.y_inner,
         self.x_outer, self.y_outer,
         self.x_min, self.x_max,
         self.y_min, self.y_max, self.drs_zones) = build_track_from_example_lap(example_lap)

        # Build a dense reference polyline (used for projecting car (x,y) -> along-track distance)
        ref_points = self._interpolate_points(self.plot_x_ref, self.plot_y_ref, interp_points=4000)
        # store as numpy arrays for vectorized ops
        self._ref_xs = np.array([p[0] for p in ref_points])
        self._ref_ys = np.array([p[1] for p in ref_points])

        # Calculate normals for the reference line
        dx = np.gradient(self._ref_xs)
        dy = np.gradient(self._ref_ys)
        norm = np.sqrt(dx**2 + dy**2)
        norm[norm == 0] = 1.0
        self._ref_nx = -dy / norm
        self._ref_ny = dx / norm

        # Build KD-Tree for fast closest-point lookup
        self.track_tree = cKDTree(np.column_stack((self._ref_xs, self._ref_ys)))

        # Determine track winding using the shoelace formula to ensure normals point outwards.
        # A positive area indicates counter-clockwise winding (normals point Left=Inside, so we flip).
        # A negative area indicates clockwise winding (normals point Left=Outside, so we keep).
        signed_area = np.sum(self._ref_xs[:-1] * self._ref_ys[1:] - self._ref_xs[1:] * self._ref_ys[:-1])
        signed_area += (self._ref_xs[-1] * self._ref_ys[0] - self._ref_xs[0] * self._ref_ys[-1])
        if signed_area > 0:
            self._ref_nx = -self._ref_nx
            self._ref_ny = -self._ref_ny

        # cumulative distances along the reference polyline (metres)
        diffs = np.sqrt(np.diff(self._ref_xs)**2 + np.diff(self._ref_ys)**2)
        self._ref_seg_len = diffs
        self._ref_cumdist = np.concatenate(([0.0], np.cumsum(diffs)))
        self._ref_total_length = float(self._ref_cumdist[-1]) if len(self._ref_cumdist) > 0 else 0.0

        # Pre-calculate interpolated world points ONCE (optimization)
        self.world_inner_points = self._interpolate_points(self.x_inner, self.y_inner)
        self.world_outer_points = self._interpolate_points(self.x_outer, self.y_outer)

        # These will hold the actual screen coordinates to draw
        self.screen_inner_points = []
        self.screen_outer_points = []
        
        # Scaling parameters (initialized to 0, calculated in update_scaling)
        self.world_scale = 1.0
        self.tx = 0
        self.ty = 0

        # Load Background
        bg_path = os.path.join("resources", "background.png")
        self.bg_texture = arcade.load_texture(bg_path) if os.path.exists(bg_path) else None

        arcade.set_background_color(arcade.color.BLACK)

        # Persistent UI Text objects (avoid per-frame allocations)
        self.lap_text = arcade.Text("", 20, self.height - 40, arcade.color.WHITE, 24, anchor_y="top")
        self.time_text = arcade.Text("", 20, self.height - 80, arcade.color.WHITE, 20, anchor_y="top")
        self.status_text = arcade.Text("", 20, self.height - 120, arcade.color.WHITE, 24, bold=True, anchor_y="top")

        # Trigger initial scaling calculation
        self.update_scaling(self.width, self.height)

        # Selection & hit-testing state for leaderboard
        self.selected_driver = None
        self.leaderboard_rects = []  # list of tuples: (code, left, bottom, right, top)
        # store previous leaderboard order for up/down arrows
        self.last_leaderboard_order = None

        # Precompute time-based gaps for the entire race once at startup.
        # This runs after all track geometry is initialised (track_tree,
        # _ref_cumdist, _ref_total_length) and injects gap_to_leader and
        # gap_to_car_ahead into every frame["drivers"][code] dict so the
        # leaderboard can display correct values with zero per-frame cost.
        self._precompute_gaps()

        # Broadcast initial telemetry state
        self._broadcast_telemetry_state()

        # Championship overlays visibility state
        self.show_drivers_championship = False
        self.show_constructors_championship = False

    _BROADCAST_INTERVAL_S = 1.0 / 30.0
    _SLOW_BROADCAST_INTERVAL_S = 1.0

    def _broadcast_telemetry_state(self, throttle=False):
        """Broadcast current telemetry state to connected clients.

        With throttle=True (per-tick playback updates) the broadcast is skipped when
        the frame is unchanged or the last one was sent too recently. Explicit state
        changes (seek, pause, speed) call without throttle and are sent immediately.
        """
        if not hasattr(self, 'telemetry_stream') or not self.telemetry_stream:
            return

        now = time.monotonic()
        frame_key = int(self.frame_index)
        last = getattr(self, '_last_broadcast', None)
        if throttle and last is not None and (
            frame_key == last[0] or now - last[1] < self._BROADCAST_INTERVAL_S
        ):
            return
        self._last_broadcast = (frame_key, now)

        # Large/static fields are only re-sent periodically (and to newly connected
        # clients by the server), not with every frame.
        include_slow = (
            not throttle
            or self.telemetry_stream.needs_slow_state()
            or now - getattr(self, '_last_slow_broadcast', 0.0) >= self._SLOW_BROADCAST_INTERVAL_S
        )
        if include_slow:
            self._last_slow_broadcast = now

        current_frame = self.frames[min(int(self.frame_index), len(self.frames) - 1)] if self.frames else None
        
        # Get current track status
        current_track_status = "GREEN"
        if current_frame:
            current_time = current_frame["t"]
            for status in self.track_statuses:
                if (current_time >= status["start_time"] and 
                    (status["end_time"] is None or current_time <= status["end_time"])):
                    current_track_status = status["status"]
                    
        # Calculate leader info (cached per frame; projection is relatively costly)
        leader_code = ""
        leader_lap = 1
        cached_leader = getattr(self, '_leader_cache', None)
        if cached_leader is not None and cached_leader[0] == frame_key:
            _, leader_code, leader_lap = cached_leader
        elif current_frame and "drivers" in current_frame:
            driver_progress = {}
            for code, pos in current_frame["drivers"].items():
                x, y = pos.get("x", 0.0), pos.get("y", 0.0)
                lap_raw = pos.get("lap", 1)
                try:
                    lap = int(lap_raw)
                except (ValueError, TypeError):
                    lap = 1
                projected_m = self._project_to_reference(x, y)
                progress_m = float((max(lap, 1) - 1) * self._ref_total_length + projected_m)
                driver_progress[code] = progress_m
                if self._ref_total_length > 0:
                    pos["fraction"] = progress_m / self._ref_total_length
                else:
                    pos["fraction"] = 0.0
                
            if driver_progress:
                leader_code = max(driver_progress.keys(), key=lambda c: driver_progress[c])
                leader_lap = current_frame["drivers"][leader_code].get("lap", 1)
            self._leader_cache = (frame_key, leader_code, leader_lap)
        
        # Format time
        t = current_frame["t"] if current_frame else 0
        hours = int(t // 3600)
        minutes = int((t % 3600) // 60)
        seconds = int(t % 60)
        time_str = f"{hours:02}:{minutes:02}:{seconds:02}"
        
        payload = {
            "frame_index": frame_key,
            "frame": current_frame,
            "track_status": current_track_status,
            "playback_speed": self.playback_speed,
            "is_paused": self.paused,
            "total_frames": self.n_frames,
            "session_data": {
                "time": time_str,
                "time_s": float(t),
                "lap": leader_lap,
                "leader": leader_code,
                "total_laps": self.total_laps
            }
        }

        if include_slow:
            # Race control events up to the current time; windows de-duplicate them.
            rc_events = []
            if current_frame and self.race_control_messages:
                frame_time = current_frame["t"]
                for msg in self.race_control_messages:
                    if msg["time"] <= frame_time:
                        rc_events.append(msg)
                    else:
                        break  # list is sorted, nothing further will match

            if getattr(self, '_hex_driver_colors', None) is None:
                self._hex_driver_colors = {
                    code: "#{:02X}{:02X}{:02X}".format(*rgb)
                    for code, rgb in self.driver_colors.items()
                }
            if getattr(self, '_track_geometry_payload', None) is None and hasattr(self, 'plot_x_ref'):
                self._track_geometry_payload = {
                    "x": self.plot_x_ref.tolist(),
                    "y": self.plot_y_ref.tolist(),
                    "x_inner": self.x_inner.tolist(),
                    "y_inner": self.y_inner.tolist(),
                    "x_outer": self.x_outer.tolist(),
                    "y_outer": self.y_outer.tolist(),
                    "rotation_deg": self.circuit_rotation,
                }

            payload["circuit_length_m"] = self.circuit_length_m
            payload["driver_colors"] = self._hex_driver_colors
            payload["has_rc_data"] = bool(self.race_control_messages)
            payload["race_control_events"] = rc_events
            if getattr(self, '_track_geometry_payload', None) is not None:
                payload["track_geometry"] = self._track_geometry_payload
            payload["lap_times"] = self._precomputed_lap_times
            payload["status_laps"] = self._precomputed_status_laps

        self.telemetry_stream.broadcast(payload)

    @staticmethod
    def _compute_lap_times(frames, session=None):
        """
        Scan the full frame array once to build deterministic lap times
        for every driver.  Returns {code: [{lap, time_s, end_time_s, tyre}, ...]}.
        """
        fallback_result = F1RaceReplayWindow._compute_fallback_lap_times_raw(frames)
        classified_fallback = F1RaceReplayWindow._classify_lap_entries(
            fallback_result,
            official_data=False,
        )

        if session is not None and hasattr(session, 'laps'):
            try:
                import pandas as pd
                import fastf1._api as ffapi
                import fastf1.utils as ffutils
                from src.lib.tyres import get_tyre_compound_int
                result = {}

                def _sector_seconds(value):
                    return float(value.total_seconds()) if pd.notna(value) else None

                for _, row in session.laps.iterrows():
                    code = row.get("Driver")
                    lap_num = row.get("LapNumber")
                    lap_time_td = row.get("LapTime")
                    tyre_str = row.get("Compound")
                    tyre_life = row.get("TyreLife")
                    
                    if pd.isna(lap_num):
                        continue
                        
                    lap = int(lap_num)
                    time_s = lap_time_td.total_seconds() if pd.notna(lap_time_td) else -1.0
                    lap_end_td = row.get("Time")
                    end_time_s = lap_end_td.total_seconds() if pd.notna(lap_end_td) else None
                    line_end_td = row.get("Sector3SessionTime")
                    line_end_s = line_end_td.total_seconds() if pd.notna(line_end_td) else end_time_s
                    
                    tyre_int = -1
                    if pd.notna(tyre_str):
                        tyre_int = get_tyre_compound_int(tyre_str)
                        
                    t_life = 0
                    if pd.notna(tyre_life):
                        t_life = int(tyre_life)
                        
                    is_pit_entry = False
                    if "PitInTime" in session.laps.columns and pd.notna(row.get("PitInTime")):
                        is_pit_entry = True
                    is_out_lap = False
                    if "PitOutTime" in session.laps.columns and pd.notna(row.get("PitOutTime")):
                        is_out_lap = True
                        
                    result.setdefault(code, []).append({
                        "lap": int(lap_num),
                        "time_s": float(time_s),
                        "end_time_s": float(end_time_s) if end_time_s is not None else None,
                        "line_time_s": float(line_end_s) if line_end_s is not None else None,
                        "tyre": tyre_int,
                        "tyre_life": t_life,
                        "sector1_s": _sector_seconds(row.get("Sector1Time")),
                        "sector2_s": _sector_seconds(row.get("Sector2Time")),
                        "sector3_s": _sector_seconds(row.get("Sector3Time")),
                        "is_pit_entry": is_pit_entry,
                        "is_pit_affected": is_pit_entry,
                        "is_out_lap": is_out_lap,
                        "fastf1_generated": bool(row.get("FastF1Generated", False)),
                        "is_accurate": bool(row.get("IsAccurate", True)),
                    })
                if result:
                    fallback_by_code = {
                        code: {entry["lap"]: entry for entry in entries}
                        for code, entries in classified_fallback.items()
                    }
                    for code, entries in result.items():
                        fallback_entries = fallback_by_code.get(code, {})
                        for entry in entries:
                            fb_entry = fallback_entries.get(entry["lap"])
                            if fb_entry is None:
                                continue
                            if entry.get("time_s", -1.0) <= 0 and fb_entry.get("time_s", -1.0) > 0:
                                entry["time_s"] = fb_entry["time_s"]
                                entry["time_source"] = "frame_backfill"
                                entry["source"] = "derived"
                                if entry.get("end_time_s") is None and fb_entry.get("end_time_s") is not None:
                                    entry["end_time_s"] = fb_entry["end_time_s"]
                                if entry.get("line_time_s") is None and fb_entry.get("end_time_s") is not None:
                                    entry["line_time_s"] = fb_entry["end_time_s"]
                                if fb_entry.get("end_time_s") is not None:
                                    replay_end = float(fb_entry["end_time_s"])
                                    entry["replay_end_time_s"] = replay_end
                                    entry["replay_line_time_s"] = replay_end
                                if fb_entry.get("start_time_s") is not None:
                                    entry["start_time_s"] = fb_entry["start_time_s"]
                            if (fb_entry.get("is_pit_affected") or fb_entry.get("is_pit")) and not entry.get("is_pit_affected"):
                                entry["is_pit_affected"] = True
                                if not entry.get("pit_confidence") or entry.get("pit_confidence") == "none":
                                    entry["pit_confidence"] = fb_entry.get("pit_confidence", "medium")
                            if fb_entry.get("is_out_lap"):
                                entry["is_out_lap"] = True
                            if fb_entry.get("is_outlier"):
                                entry["is_outlier"] = True
                            if fb_entry.get("pace_baseline_s") is not None and entry.get("pace_baseline_s") is None:
                                entry["pace_baseline_s"] = fb_entry["pace_baseline_s"]

                    F1RaceReplayWindow._fill_missing_official_tyre_life(result)
                    replay_time_offset_s = F1RaceReplayWindow._estimate_official_replay_time_offset(
                        result,
                        classified_fallback,
                    )
                    F1RaceReplayWindow._attach_replay_aligned_lap_times(
                        result,
                        replay_time_offset_s,
                        classified_fallback,
                    )
                    try:
                        _, stream_data, _ = ffapi._extended_timing_data(session.api_path)
                        required_stream_cols = {"Driver", "Time", "Position", "GapToLeader", "IntervalToPositionAhead"}
                        missing_stream_cols = required_stream_cols.difference(stream_data.columns)
                        if missing_stream_cols:
                            raise KeyError(
                                f"extended timing data missing columns: {sorted(missing_stream_cols)}"
                            )
                        number_to_code = {}
                        code_to_number = {}
                        if (
                            hasattr(session, "results")
                            and session.results is not None
                            and not session.results.empty
                            and "DriverNumber" in session.results.columns
                            and "Abbreviation" in session.results.columns
                        ):
                            for _, res_row in session.results.iterrows():
                                drv_num = res_row.get("DriverNumber")
                                code = res_row.get("Abbreviation")
                                if pd.notna(drv_num) and pd.notna(code):
                                    drv_num = str(drv_num)
                                    code = str(code)
                                    number_to_code[drv_num] = code
                                    code_to_number[code] = drv_num
                        if (
                            "DriverNumber" in session.laps.columns
                            and "Driver" in session.laps.columns
                        ):
                            for _, lap_row in (
                                session.laps[["DriverNumber", "Driver"]]
                                .dropna()
                                .drop_duplicates()
                                .iterrows()
                            ):
                                drv_num = str(lap_row["DriverNumber"])
                                code = str(lap_row["Driver"])
                                number_to_code.setdefault(drv_num, code)
                                code_to_number.setdefault(code, drv_num)

                        official_pos_lookup = {}
                        if (
                            "Driver" in session.laps.columns
                            and "LapNumber" in session.laps.columns
                            and "Position" in session.laps.columns
                        ):
                            for _, sess_lap_row in session.laps[["Driver", "LapNumber", "Position"]].dropna(subset=["Driver", "LapNumber"]).iterrows():
                                try:
                                    pos_val = sess_lap_row.get("Position")
                                    pos_int = int(pos_val) if pd.notna(pos_val) else None
                                    official_pos_lookup[(str(sess_lap_row["Driver"]), int(sess_lap_row["LapNumber"]))] = pos_int
                                except (TypeError, ValueError):
                                    continue

                        def _parse_timing_delta(raw_value, row_position=None):
                            leader_row = str(row_position or "") == "1"
                            if pd.isna(raw_value):
                                return 0.0 if leader_row else None
                            gap_text = str(raw_value).strip()
                            if not gap_text:
                                return 0.0 if leader_row else None
                            upper_text = gap_text.upper()
                            if upper_text.startswith("LAP") or upper_text.endswith(" L") or upper_text.endswith("L"):
                                return 0.0 if leader_row else None
                            gap_td = ffutils.to_timedelta(gap_text)
                            if gap_td is not None:
                                return float(gap_td.total_seconds())
                            return None

                        lap_match_data = {}
                        for code, entries in result.items():
                            drv_num = code_to_number.get(code)
                            if not drv_num:
                                continue
                            drv_stream_rows = stream_data[stream_data["Driver"].astype(str) == drv_num]
                            if drv_stream_rows.empty:
                                continue
                            for lap_entry in entries:
                                lap_no = lap_entry.get("lap")
                                gap_s = None
                                target_time_s = lap_entry.get("line_time_s")
                                if target_time_s is None:
                                    target_time_s = lap_entry.get("end_time_s")
                                if target_time_s is None:
                                    continue
                                first_time = pd.to_timedelta(float(target_time_s), unit="s")
                                official_pos = official_pos_lookup.get((code, lap_no))
                                time_delta = (drv_stream_rows["Time"] - first_time).abs()
                                local_window = drv_stream_rows[time_delta <= pd.to_timedelta(20, unit="s")]
                                matched_stream_row = None
                                if official_pos is not None and not local_window.empty:
                                    pos_rows = local_window[local_window["Position"] == official_pos]
                                    if not pos_rows.empty:
                                        ref_idx = (pos_rows["Time"] - first_time).abs().idxmin()
                                        matched_stream_row = pos_rows.loc[ref_idx]
                                if matched_stream_row is None and not local_window.empty:
                                    ref_idx = (local_window["Time"] - first_time).abs().idxmin()
                                    matched_stream_row = local_window.loc[ref_idx]
                                if matched_stream_row is None:
                                    candidate_rows = drv_stream_rows[drv_stream_rows["Time"] <= first_time]
                                    if official_pos is not None and not candidate_rows.empty:
                                        pos_rows = candidate_rows[candidate_rows["Position"] == official_pos]
                                        if not pos_rows.empty:
                                            ref_idx = (pos_rows["Time"] - first_time).abs().idxmin()
                                            matched_stream_row = pos_rows.loc[ref_idx]
                                    if matched_stream_row is None and not candidate_rows.empty:
                                        matched_stream_row = candidate_rows.sort_values("Time").iloc[-1]
                                if matched_stream_row is None:
                                    ref_idx = (drv_stream_rows["Time"] - first_time).abs().idxmin()
                                    matched_stream_row = drv_stream_rows.loc[ref_idx]
                                matched_position = matched_stream_row.get("Position")

                                interval_chain_reliable = False
                                interval_quality_rows = local_window
                                target_position = official_pos
                                if target_position is None and pd.notna(matched_position):
                                    try:
                                        target_position = int(matched_position)
                                    except (TypeError, ValueError):
                                        target_position = None
                                if target_position is not None and not interval_quality_rows.empty:
                                    interval_quality_rows = interval_quality_rows[
                                        interval_quality_rows["Position"] == target_position
                                    ]
                                if not interval_quality_rows.empty:
                                    scored_intervals = []
                                    for _, cand_row in interval_quality_rows.iterrows():
                                        cand_interval_s = _parse_timing_delta(
                                            cand_row.get("IntervalToPositionAhead")
                                        )
                                        if cand_interval_s is None:
                                            continue
                                        cand_dt_s = abs(
                                            float((cand_row["Time"] - first_time).total_seconds())
                                        )
                                        scored_intervals.append((cand_dt_s, float(cand_interval_s)))
                                    if scored_intervals:
                                        scored_intervals.sort(key=lambda item: item[0])
                                        close_intervals = [
                                            val for dt_s, val in scored_intervals[:4] if dt_s <= 6.0
                                        ]
                                        if len(close_intervals) >= 2:
                                            interval_chain_reliable = (
                                                max(close_intervals) - min(close_intervals) <= 1.0
                                            )
                                gap_s = _parse_timing_delta(
                                    matched_stream_row.get("GapToLeader"), matched_position
                                )
                                interval_s = _parse_timing_delta(
                                    matched_stream_row.get("IntervalToPositionAhead")
                                )
                                if gap_s is None and interval_s is None:
                                    continue

                                if matched_stream_row.get("Time") is not None and pd.notna(matched_stream_row.get("Time")):
                                    lap_entry["official_stream_time_s"] = float(
                                        matched_stream_row["Time"].total_seconds()
                                    )
                                if pd.notna(matched_position):
                                    try:
                                        lap_entry["official_stream_position"] = int(matched_position)
                                    except (TypeError, ValueError):
                                        pass
                                if interval_s is not None:
                                    lap_entry["official_interval_to_ahead_s"] = float(interval_s)

                                lap_match_data.setdefault(int(lap_no), []).append(
                                    {
                                        "code": code,
                                        "entry": lap_entry,
                                        "official_pos": official_pos,
                                        "matched_pos": (
                                            int(matched_position)
                                            if pd.notna(matched_position)
                                            else None
                                        ),
                                        "gap_s": gap_s,
                                        "interval_s": interval_s,
                                        "interval_chain_reliable": interval_chain_reliable,
                                    }
                                )

                        # Reconstruct a coherent per-lap official gap ladder. Direct GapToLeader
                        # remains authoritative when present. IntervalToPositionAhead is only used
                        # to fill gaps where GapToLeader is absent/non-numeric.
                        for _, lap_items in lap_match_data.items():
                            ordered_items = sorted(
                                lap_items,
                                key=lambda item: (
                                    item["official_pos"] is None,
                                    item["official_pos"]
                                    if item["official_pos"] is not None
                                    else (
                                        item["matched_pos"]
                                        if item["matched_pos"] is not None
                                        else 999
                                    ),
                                    item["code"],
                                ),
                            )
                            assigned_by_pos = {}
                            for item in ordered_items:
                                pos = item["official_pos"]
                                if pos is None:
                                    pos = item["matched_pos"]
                                if pos is None:
                                    continue

                                direct_gap_s = item["gap_s"]
                                if pos == 1:
                                    assigned_gap_s = 0.0
                                    source = "direct"
                                else:
                                    prev_gap_s = assigned_by_pos.get(pos - 1)
                                    predicted_gap_s = None
                                    if (
                                        prev_gap_s is not None
                                        and item["interval_s"] is not None
                                        and item.get("interval_chain_reliable")
                                    ):
                                        predicted_gap_s = float(prev_gap_s) + float(item["interval_s"])

                                    assigned_gap_s = None
                                    source = None
                                    if direct_gap_s is not None:
                                        assigned_gap_s = float(direct_gap_s)
                                        source = "direct"
                                    elif predicted_gap_s is not None:
                                        assigned_gap_s = float(predicted_gap_s)
                                        source = "interval_chain"

                                if assigned_gap_s is None:
                                    continue
                                assigned_by_pos[pos] = assigned_gap_s
                                item["entry"]["official_gap_to_leader_s"] = float(assigned_gap_s)
                                item["entry"]["official_gap_source"] = source
                    except Exception as e:
                        print(f"Warning: official gap enrichment failed, using fallback gaps where needed: {e}")
                    try:
                        import pandas as pd
                        results_df = session.results
                        if results_df is not None and not results_df.empty:
                            winner_rows = results_df[results_df["ClassifiedPosition"] == "1"]
                            if not winner_rows.empty:
                                winner_row = winner_rows.iloc[0]
                                winner_code = winner_row.get("Abbreviation")
                                winner_laps = int(winner_row.get("Laps", 0) or 0)
                                if winner_code in result and winner_laps > 0:
                                    winner_entries = {e["lap"]: e for e in result[winner_code]}
                                    winner_entry = winner_entries.get(winner_laps)
                                    if winner_entry is not None:
                                        winner_entry["official_finish_gap_s"] = 0.0

                                for _, res_row in results_df.iterrows():
                                    code = res_row.get("Abbreviation")
                                    if code not in result:
                                        continue
                                    if str(res_row.get("Status", "")) != "Finished":
                                        continue
                                    laps_done = int(res_row.get("Laps", 0) or 0)
                                    if winner_laps <= 0 or laps_done != winner_laps:
                                        continue
                                    gap_td = res_row.get("Time")
                                    if code == winner_code:
                                        gap_s = 0.0
                                    elif pd.isna(gap_td):
                                        continue
                                    else:
                                        gap_s = float(gap_td.total_seconds())
                                    lap_entry = next((e for e in result[code] if e["lap"] == winner_laps), None)
                                    if lap_entry is not None:
                                        lap_entry["official_finish_gap_s"] = gap_s

                            for _, res_row in results_df.iterrows():
                                code = str(res_row.get("Abbreviation", "")).strip()
                                if not code:
                                    continue
                                laps_completed = res_row.get("Laps")
                                if pd.isna(laps_completed):
                                    continue
                                try:
                                    terminal_lap = int(laps_completed)
                                except (TypeError, ValueError):
                                    continue

                                status_text = str(res_row.get("Status", "")).strip()
                                classified_pos = str(res_row.get("ClassifiedPosition", "")).strip()

                                def _is_terminal_event_entry(entry):
                                    if entry is None:
                                        return False
                                    if entry.get("time_s", -1.0) <= 0:
                                        return True
                                    if entry.get("fastf1_generated"):
                                        return True
                                    if not entry.get("is_accurate", True):
                                        return True
                                    return False

                                code_entries = result.setdefault(code, [])
                                completed_entry = next(
                                    (e for e in code_entries if e.get("lap") == terminal_lap),
                                    None,
                                )
                                terminal_entry = next(
                                    (
                                        e for e in code_entries
                                        if e.get("lap") == terminal_lap + 1
                                        and _is_terminal_event_entry(e)
                                    ),
                                    None,
                                )
                                if (
                                    terminal_entry is not None
                                    and completed_entry is not None
                                ):
                                    completed_time_s = (
                                        completed_entry.get("line_time_s")
                                        if completed_entry.get("line_time_s") is not None
                                        else completed_entry.get("end_time_s")
                                    )
                                    terminal_time_s = (
                                        terminal_entry.get("line_time_s")
                                        if terminal_entry.get("line_time_s") is not None
                                        else terminal_entry.get("end_time_s")
                                    )
                                    if (
                                        terminal_time_s is None
                                        or completed_time_s is None
                                        or terminal_time_s <= completed_time_s
                                    ):
                                        terminal_entry = None

                                has_follow_on_terminal_event = terminal_entry is not None
                                has_same_lap_terminal_event = (
                                    not has_follow_on_terminal_event
                                    and _is_terminal_event_entry(completed_entry)
                                )
                                if classified_pos != "R":
                                    continue
                                if not (has_follow_on_terminal_event or has_same_lap_terminal_event):
                                    continue

                                if terminal_entry is None:
                                    terminal_entry = completed_entry

                                if terminal_entry is None:
                                    terminal_entry = {
                                        "lap": terminal_lap,
                                        "time_s": -1.0,
                                        "end_time_s": None,
                                        "line_time_s": None,
                                        "tyre": -1,
                                        "tyre_life": 0,
                                        "is_pit": False,
                                        "source": "official",
                                    }
                                    code_entries.append(terminal_entry)

                                terminal_entry["is_terminal_lap"] = True
                                terminal_event_time_s = (
                                    terminal_entry.get("replay_line_time_s")
                                    if terminal_entry.get("replay_line_time_s") is not None
                                    else terminal_entry.get("replay_end_time_s")
                                )
                                if terminal_event_time_s is None:
                                    terminal_event_time_s = (
                                        terminal_entry.get("line_time_s")
                                        if terminal_entry.get("line_time_s") is not None
                                        else terminal_entry.get("end_time_s")
                                    )
                                if terminal_event_time_s is not None:
                                    terminal_entry["terminal_event_time_s"] = terminal_event_time_s
                                if (
                                    not status_text
                                    or status_text in {"Finished", "Lapped"}
                                    or status_text.startswith("+")
                                ):
                                    terminal_entry["result_status"] = "Retired"
                                else:
                                    terminal_entry["result_status"] = status_text
                    except Exception as e:
                        print(f"Warning: result-status enrichment failed, continuing without terminal/result metadata: {e}")
                    return F1RaceReplayWindow._classify_lap_entries(result, official_data=True)
            except Exception as e:
                print(f"Error parsing official lap times: {e}")

        return classified_fallback

    @staticmethod
    def _estimate_official_replay_time_offset(official_result, fallback_result):
        diffs = []
        for code, entries in official_result.items():
            fallback_entries = {
                entry.get("lap"): entry
                for entry in fallback_result.get(code, [])
                if isinstance(entry.get("end_time_s"), (int, float))
            }
            for entry in entries:
                if entry.get("time_source") == "frame_backfill":
                    continue
                lap = entry.get("lap")
                fb_entry = fallback_entries.get(lap)
                line_time_s = entry.get("line_time_s")
                if (
                    fb_entry is None
                    or not isinstance(line_time_s, (int, float))
                ):
                    continue
                diff = float(line_time_s) - float(fb_entry["end_time_s"])
                if 0.0 <= diff <= 8 * 3600:
                    diffs.append(diff)
        if len(diffs) < 5:
            return None
        diffs.sort()
        return float(diffs[len(diffs) // 2])

    @staticmethod
    def _attach_replay_aligned_lap_times(result, replay_time_offset_s, fallback_result=None):
        fallback_by_code = {}
        if fallback_result:
            fallback_by_code = {
                code: {
                    entry.get("lap"): entry
                    for entry in entries
                    if isinstance(entry.get("end_time_s"), (int, float))
                }
                for code, entries in fallback_result.items()
            }

        for code, entries in result.items():
            fallback_entries = fallback_by_code.get(code, {})
            for entry in entries:
                if entry.get("time_source") == "frame_backfill":
                    fb_entry = fallback_entries.get(entry.get("lap"))
                    if fb_entry is not None and isinstance(fb_entry.get("end_time_s"), (int, float)):
                        replay_end = float(fb_entry["end_time_s"])
                        entry.setdefault("replay_line_time_s", replay_end)
                        entry.setdefault("replay_end_time_s", replay_end)

                if replay_time_offset_s is None:
                    continue

                for src_key, dst_key in (
                    ("line_time_s", "replay_line_time_s"),
                    ("end_time_s", "replay_end_time_s"),
                ):
                    if isinstance(entry.get(dst_key), (int, float)):
                        continue
                    src_val = entry.get(src_key)
                    if not isinstance(src_val, (int, float)):
                        continue
                    aligned_val = float(src_val) - replay_time_offset_s
                    if aligned_val >= 0:
                        entry[dst_key] = aligned_val

    @staticmethod
    def _fill_missing_official_tyre_life(result):
        def _iter_stints(entries):
            current = []
            prev = None
            for entry in entries:
                tyre = entry.get("tyre", -1)
                if tyre == -1:
                    if current:
                        yield current
                        current = []
                    prev = entry
                    continue
                new_stint = (
                    not current
                    or prev is None
                    or entry.get("lap") != prev.get("lap", 0) + 1
                    or entry.get("tyre") != prev.get("tyre")
                    or entry.get("is_out_lap")
                    or prev.get("is_pit_entry")
                )
                if new_stint:
                    if current:
                        yield current
                    current = [entry]
                else:
                    current.append(entry)
                prev = entry
            if current:
                yield current

        for entries in result.values():
            entries.sort(key=lambda item: item.get("lap", 0))
            for stint in _iter_stints(entries):
                known = [
                    (int(entry["lap"]), int(entry["tyre_life"]))
                    for entry in stint
                    if isinstance(entry.get("tyre_life"), (int, float))
                    and int(entry.get("tyre_life", 0)) > 0
                ]
                if known:
                    anchor_lap, anchor_life = known[0]
                    for entry in stint:
                        if int(entry.get("tyre_life", 0)) > 0:
                            continue
                        inferred = anchor_life + (int(entry["lap"]) - anchor_lap)
                        if inferred > 0:
                            entry["tyre_life"] = inferred
                    continue

                first_entry = stint[0]
                if first_entry.get("is_out_lap") or int(first_entry.get("lap", 0)) == 1:
                    for idx, entry in enumerate(stint, start=1):
                        if int(entry.get("tyre_life", 0)) <= 0:
                            entry["tyre_life"] = idx

    @staticmethod
    def _compute_fallback_lap_times_raw(frames, min_lap_time_s=30.0, max_lap_time_s=7200.0):
        lap_start_t = {}    # code -> session time when current lap began
        current_lap = {}    # code -> last seen lap number
        result = {}         # code -> list of lap time entries

        for frame in frames:
            t = frame.get("t", 0)
            drivers = frame.get("drivers", {})
            for code, drv in drivers.items():
                lap = drv.get("lap")
                if lap is None:
                    continue

                prev_lap = current_lap.get(code)
                if prev_lap is None:
                    current_lap[code] = lap
                    lap_start_t[code] = t
                    result.setdefault(code, [])
                    continue

                if lap > prev_lap:
                    lap_time = t - lap_start_t.get(code, t)
                    tyre = int(round(drv.get("tyre", 0)))
                    tyre_life = int(round(drv.get("tyre_life", 0)))

                    if min_lap_time_s < lap_time < max_lap_time_s and prev_lap >= 2:
                        result.setdefault(code, []).append({
                            "lap": prev_lap,
                            "time_s": float(lap_time),
                            "end_time_s": float(t),
                            "tyre": tyre,
                            "tyre_life": tyre_life,
                            "start_time_s": float(lap_start_t.get(code, t)),
                        })

                    current_lap[code] = lap
                    lap_start_t[code] = t

        return result

    @staticmethod
    def _classify_lap_entries(result, official_data=False):
        """
        Enrich lap entries with derived metadata so insight windows can
        distinguish pit laps, out laps, and generic slow-lap outliers even
        when official pit timing fields are unavailable.
        """
        for entries in result.values():
            entries.sort(key=lambda e: e["lap"])
            clean_history = []
            gap_clock_s = 0.0

            for i, entry in enumerate(entries):
                next_entry = entries[i + 1] if i + 1 < len(entries) else None
                entry.setdefault("source", "official" if official_data else "derived")
                entry.setdefault("is_pit_entry", bool(entry.get("is_pit", False)))
                entry.setdefault("is_pit_affected", bool(entry.get("is_pit_entry", False) or entry.get("is_pit", False)))
                entry.setdefault("is_out_lap", False)
                entry.setdefault("is_outlier", False)
                entry.setdefault(
                    "pit_confidence",
                    "official" if entry.get("is_pit_entry") and entry.get("source") == "official" else "none",
                )

                baseline_pool = clean_history[-5:]
                baseline = None
                if baseline_pool:
                    baseline = sorted(baseline_pool)[len(baseline_pool) // 2]
                    entry["pace_baseline_s"] = round(float(baseline), 3)

                time_s = entry.get("time_s", -1.0)
                if time_s > 0:
                    gap_clock_s += float(time_s)
                    entry["gap_clock_s"] = gap_clock_s
                else:
                    entry["gap_clock_s"] = None
                if (
                    entry.get("source") != "official"
                    and not entry.get("is_pit_affected")
                    and baseline is not None
                    and time_s > 0
                    and entry["lap"] > 1
                ):
                    tyre = entry.get("tyre", -1)
                    tyre_life = entry.get("tyre_life", -1)
                    next_tyre = next_entry.get("tyre", -1) if next_entry else -1
                    next_tyre_life = next_entry.get("tyre_life", -1) if next_entry else -1

                    compound_change = (
                        next_entry is not None
                        and tyre != -1
                        and next_tyre != -1
                        and next_tyre != tyre
                    )
                    age_reset = (
                        next_entry is not None
                        and tyre_life >= 0
                        and next_tyre_life >= 0
                        and next_tyre_life <= 2
                        and next_tyre_life + 1 < tyre_life
                    )
                    severe_delta = (time_s - baseline) >= max(12.0, baseline * 0.12)
                    moderate_delta = (time_s - baseline) >= max(7.0, baseline * 0.08)

                    if severe_delta and (compound_change or age_reset):
                        entry["is_pit_affected"] = True
                        entry["pit_confidence"] = "high"
                    elif moderate_delta and age_reset:
                        entry["is_pit_affected"] = True
                        entry["pit_confidence"] = "medium"
                    elif severe_delta:
                        entry["is_outlier"] = True

                if entry.get("is_pit_entry") and next_entry and next_entry["lap"] == entry["lap"] + 1:
                    next_entry["is_out_lap"] = True

                entry["is_pit"] = bool(entry.get("is_pit_affected"))

                if (
                    time_s > 0
                    and not entry.get("is_pit_affected")
                    and not entry.get("is_out_lap")
                    and not entry.get("is_outlier")
                ):
                    clean_history.append(time_s)

        return result

    @staticmethod
    def _compute_status_laps(frames, track_statuses):
        """
        Map track status periods to leader lap numbers.
        Returns a list of {"status": str, "start_lap": int, "end_lap": int}.

        Status codes: "4" = Safety Car, "6" = VSC, "7" = VSC Ending,
                      "5" = Red Flag.
        """
        if not track_statuses or not frames:
            return []

        # Build a time → leader lap lookup from frames
        # (sample every 25th frame for speed; 1 sample per second is plenty)
        time_to_lap = []
        for i in range(0, len(frames), 25):
            f = frames[i]
            t = f.get("t", 0)
            lap = f.get("lap", 1)
            time_to_lap.append((t, int(lap)))

        def _lap_at_time(target_t):
            """Binary-ish lookup for leader lap at a given session time."""
            best_lap = 1
            for t, lap in time_to_lap:
                if t <= target_t:
                    best_lap = lap
                else:
                    break
            return best_lap

        result = []
        for status in track_statuses:
            code = str(status.get("status", ""))
            if code not in ("4", "5", "6", "7"):
                continue
            start_t = status.get("start_time", 0)
            end_t = status.get("end_time")
            start_lap = _lap_at_time(start_t)
            end_lap = _lap_at_time(end_t) if end_t else start_lap
            # Merge consecutive entries with same status
            if result and result[-1]["status"] == code and result[-1]["end_lap"] >= start_lap - 1:
                result[-1]["end_lap"] = max(result[-1]["end_lap"], end_lap)
            else:
                result.append({
                    "status": code,
                    "start_lap": start_lap,
                    "end_lap": end_lap,
                })
        return result

    def _interpolate_points(self, xs, ys, interp_points=2000):
        t_old = np.linspace(0, 1, len(xs))
        t_new = np.linspace(0, 1, interp_points)
        xs_i = np.interp(t_new, t_old, xs)
        ys_i = np.interp(t_new, t_old, ys)
        return list(zip(xs_i, ys_i))

    def _project_to_reference(self, x, y):
        if self._ref_total_length == 0.0:
            return 0.0

        # Vectorized nearest-point lookup using KD-Tree (O(log N))
        _, idx = self.track_tree.query([x, y])
        idx = int(idx)

        # For a slightly better estimate, optionally project onto the adjacent segment
        if idx < len(self._ref_xs) - 1:

            x1, y1 = self._ref_xs[idx], self._ref_ys[idx]
            x2, y2 = self._ref_xs[idx+1], self._ref_ys[idx+1]
            vx, vy = x2 - x1, y2 - y1
            seg_len2 = vx*vx + vy*vy
            if seg_len2 > 0:
                t = ((x - x1) * vx + (y - y1) * vy) / seg_len2
                t_clamped = max(0.0, min(1.0, t))
                proj_x = x1 + t_clamped * vx
                proj_y = y1 + t_clamped * vy
                # distance along segment from x1,y1
                seg_dist = np.sqrt((proj_x - x1)**2 + (proj_y - y1)**2)
                return float(self._ref_cumdist[idx] + seg_dist)

        # Fallback: return the cumulative distance at the closest dense sample
        return float(self._ref_cumdist[idx])

    def _precompute_gaps(self) -> None:
        """Compute true time-based gaps for every driver at every replay frame.

        Injects two new keys into each ``frame["drivers"][code]`` mapping so
        that ``LeaderboardComponent`` can display physically correct gaps
        without performing any calculation at draw time.

        Injected keys
        -------------
        ``gap_to_leader`` : float
            Seconds by which this driver trails the race leader at this
            frame.  0.0 for the leader itself.
        ``gap_to_car_ahead`` : float
            Interval gap in seconds to the car directly ahead (one rank
            better).  0.0 for the race leader.

        Algorithm
        ---------
        1.  Build a shared time vector ``t_array`` from ``frame["t"]``.
        2.  For each driver, extract (x, y, lap) arrays in a two-stage
            list-comprehension to minimise dict-lookup overhead.
        3.  Project all N positions onto the reference polyline with a
            **single batched KD-tree call per driver** — O(D log N) total
            rather than O(DN) individual scalar calls.
        4.  Compute cumulative race progress:
                progress_m = (lap − 1) × ref_total + cumdist_at_nearest
            This bypasses the ``dist`` field, which resets to 0 at the
            start of every lap due to an unfixed bug in the telemetry
            pipeline (``total_dist_so_far`` is initialised but never
            updated in ``_process_single_driver``).
        5.  Apply a start/finish-line wrap-around correction before
            ``np.maximum.accumulate``: any lap-1 sample whose projected
            cumdist exceeds half the track length is physically located
            *before* the start line (cumdist wrapped through
            ref_total → 0).  Subtracting ref_total restores its correct
            sub-zero position so ``accumulate`` does not lock the driver
            at a false one-lap-ahead progress value for the entire first
            lap.  ``np.maximum.accumulate`` is then applied to enforce
            strict monotonicity, absorbing GPS noise, pit-lane
            oscillations, and any remaining rounding artefacts.  This
            satisfies ``np.interp``'s requirement for a non-decreasing
            ``xp`` array.
        6.  Identify the race leader per frame as the driver with the
            maximum ``progress_m``.  Frames are grouped by their leader to
            enable fully vectorised ``np.interp`` calls across all frames
            that share the same leader.
        7.  Invert the leader's progress-vs-time curve with ``np.interp``:
                gap_to_leader = t_now − interp(progress[d], progress[leader], t)
            The interpolation finds the time at which the leader occupied
            driver d's current track position.  Out-of-range inputs are
            clamped to boundary values by np.interp (safe: gives 0.0 gap at
            the start when all cars share the same position history window).
        8.  Sort drivers by progress at every frame.  Derive the interval
            gap as the difference of consecutive leader-gaps:
                gap_to_car_ahead[d@rank p] =
                    gap_to_leader[d@rank p] − gap_to_leader[d@rank p−1]
            This reuses the already-computed leader-gap matrix without a
            second round of interpolation.
        9.  Clamp all values to ≥ 0.0 to absorb floating-point rounding.
        10. Inject both values into the frame dicts.

        Complexity
        ----------
        Time  : O(D × N) for extraction; O(D × log N) for KD-tree batch;
                O(D × N) for accumulate, argmax, argsort, and inject.
        Space : O(D × N) for the progress, gap_leader, gap_interval, and
                sorted_rows matrices.  All freed on method return.
        For a typical 90-min race (D=20, N≈135 000) this completes in
        well under 2 s on modern hardware.

        Notes
        -----
        *  Only ``_ref_cumdist``, ``track_tree``, and ``_ref_total_length``
           are required — no dependency on ``_project_to_reference``'s
           segment-correction step.  Position error from using only the
           nearest KD-tree node is < 1 m on a 4 000-point reference
           polyline, producing < 15 ms of gap error at race pace: below the
           0.1 s display resolution.
        *  ``self.frames`` is mutated in place.  Existing keys are
           unaffected.  Cached ``.pkl`` files are never written to.
        """
        if not self.frames or self._ref_total_length <= 0.0:
            return

        t_wall_start = time.perf_counter()
        n_frames = len(self.frames)

        # ----------------------------------------------------------------
        # 1.  Driver codes — taken from the first frame.  The telemetry
        #     pipeline guarantees all frames contain the same driver set
        #     (missing samples are forward-filled during resampling).
        #     We verify this assumption below during extraction (C3).
        # ----------------------------------------------------------------
        driver_codes = list(self.frames[0]["drivers"].keys())
        n_drivers = len(driver_codes)
        if n_drivers == 0:
            return

        # ----------------------------------------------------------------
        # 2.  Shared time vector and per-driver position / lap arrays.
        #
        #     Two-stage extraction: collect the inner driver dict once per
        #     driver to avoid the double dict-lookup in tight list-comps.
        # ----------------------------------------------------------------
        t_array = np.array([f["t"] for f in self.frames], dtype=np.float64)

        x_arrs   = {}   # code -> float64 [N]
        y_arrs   = {}
        lap_arrs = {}

        # C3: use .get() so a driver absent from any frame does not raise
        # a KeyError.  If a driver is missing from at least one frame the
        # entire driver is excluded from gap computation rather than
        # silently producing a partial (and potentially wrong) result.
        _verified_codes = []
        for code in driver_codes:
            driver_dicts = [f["drivers"].get(code) for f in self.frames]
            if any(d is None for d in driver_dicts):
                print(
                    f"⚠ Gap engine: driver '{code}' absent from "
                    f"{sum(1 for d in driver_dicts if d is None)} frame(s) "
                    f"— excluded from gap computation"
                )
                continue
            x_arrs[code]   = np.array([d["x"]          for d in driver_dicts], dtype=np.float64)
            y_arrs[code]   = np.array([d["y"]          for d in driver_dicts], dtype=np.float64)
            lap_raw        = np.array([d.get("lap", 1) for d in driver_dicts], dtype=np.float64)
            lap_arrs[code] = np.maximum(lap_raw, 1.0)
            _verified_codes.append(code)
        driver_codes = _verified_codes
        n_drivers    = len(driver_codes)
        if n_drivers == 0:
            return

        # ----------------------------------------------------------------
        # 3, 4 & 5.  Batch KD-tree projection → S/F correction → monotone
        #            progress_m.
        # ----------------------------------------------------------------
        progress_m = {}   # code -> float64 [N]
        recon_laps_dict = {}
        projected_dict = {}
        half_track = 0.75 * self._ref_total_length

        for code in driver_codes:
            xy = np.column_stack([x_arrs[code], y_arrs[code]])   # [N, 2]
            _, nn_idxs = self.track_tree.query(xy)                # [N] int

            # Cumulative track distance at the nearest reference node.
            projected = self._ref_cumdist[nn_idxs]                # [N] metres
            projected_dict[code] = projected

            # Reconstruct clean, timing-lag-free lap count from track wraps
            start_lap = lap_arrs[code][0]
            crossed_mask = projected <= half_track
            first_crossing_idx = np.argmax(crossed_mask) if np.any(crossed_mask) else len(projected)
            
            wraps = (projected[:-1] > 0.75 * self._ref_total_length) & (projected[1:] < 0.25 * self._ref_total_length)
            if first_crossing_idx < len(projected):
                wraps[:first_crossing_idx] = False
                
            recon_laps = np.full(len(projected), start_lap, dtype=np.float64)
            recon_laps[1:] += np.cumsum(wraps)
            recon_laps_dict[code] = recon_laps

            # Total race progress from the start of the formation lap.
            pm = (recon_laps - 1.0) * self._ref_total_length + projected

            # C1 — Start/finish wrap-around correction.
            # Subtract ref_total_length for starting grid positions to keep grid progress near 0
            if start_lap <= 2.0:
                sf_wrap = np.zeros(len(projected), dtype=bool)
                sf_wrap[:first_crossing_idx] = (recon_laps[:first_crossing_idx] == start_lap) & (projected[:first_crossing_idx] > half_track)
                pm[sf_wrap] -= self._ref_total_length

            # Enforce monotonicity: a car cannot move backwards.
            # np.maximum.accumulate produces a non-decreasing sequence
            # which satisfies np.interp's xp requirement exactly.
            progress_m[code] = np.maximum.accumulate(pm)

        # C4 — Release coordinate arrays; they are not needed beyond this
        # point.  Frees ~65 MB during long-race startup.
        del x_arrs, y_arrs, lap_arrs

        # ----------------------------------------------------------------
        # 6.  Leader identification per frame.
        # ----------------------------------------------------------------
        # pm_matrix[d, i] = progress of driver d at frame i  — [D, N]
        pm_matrix  = np.stack([progress_m[c] for c in driver_codes], axis=0)
        leader_row = np.argmax(pm_matrix, axis=0)   # [N]  int row-index

        # ----------------------------------------------------------------
        # 7.  gap_to_leader via np.interp time-inversion.
        #
        #     For driver d at frame i where leader L leads:
        #         gap = t[i] − interp(progress[d][i], progress[L], t)
        #
        #     We group frames by their leader so each driver's full
        #     progress array can be used as interpolation knots in a
        #     single vectorised call per (leader, driver) pair.
        # ----------------------------------------------------------------
        gap_leader  = np.zeros((n_drivers, n_frames), dtype=np.float64)
        frame_range = np.arange(n_frames)
        interp_time_matrix = np.zeros((n_drivers, n_frames), dtype=np.float64)

        for ldr_row_id in np.unique(leader_row):
            ldr_code = driver_codes[int(ldr_row_id)]
            ldr_pm   = progress_m[ldr_code]                 # [N] monotone

            mask  = leader_row == ldr_row_id                # [N] bool
            fidxs = frame_range[mask]                       # frame indices
            t_sub = t_array[fidxs]

            for d_idx, code in enumerate(driver_codes):
                if code == ldr_code:
                    # The leader's gap to itself is 0.0 by definition.
                    interp_time_matrix[d_idx, fidxs] = t_sub
                    continue

                # Driver d's progress at frames where ldr_code leads.
                d_pm_sub = progress_m[code][fidxs]

                # Time at which the leader occupied driver d's position.
                # np.interp clamps out-of-range values to boundary values:
                # drivers ahead of the leader's earliest recorded position
                # map to t[0], giving a ~0 gap — correct at race start.
                t_ldr_at_d = np.interp(d_pm_sub, ldr_pm, t_array)
                interp_time_matrix[d_idx, fidxs] = t_ldr_at_d

                gap = t_sub - t_ldr_at_d

                # Clamp: small negative values can arise in the opening
                # frames when all cars share the same starting window and
                # GPS quantisation makes one appear briefly ahead.
                np.clip(gap, 0.0, None, out=gap)

                gap_leader[d_idx, fidxs] = gap

        # ----------------------------------------------------------------
        # 8.  Interval gap derived from consecutive leader-gap differences.
        #
        #     Sort drivers by progress at every frame (stable sort preserves
        #     previous-frame order on ties, matching leaderboard ordering).
        #
        #     For the driver at rank p at frame i:
        #         interval = gap_leader[rank p] − gap_leader[rank p−1]
        #
        #     Advanced indexing over N frames simultaneously avoids any
        #     Python loop over the frame axis.
        # ----------------------------------------------------------------
        # sorted_rows[rank, frame] = row index in driver_codes
        sorted_rows  = np.argsort(-pm_matrix, axis=0, kind="stable")  # [D, N]
        gap_interval = np.zeros((n_drivers, n_frames), dtype=np.float64)

        for p in range(1, n_drivers):
            d_rows     = sorted_rows[p,     :]   # [N] row-idxs at rank p
            ahead_rows = sorted_rows[p - 1, :]   # [N] row-idxs at rank p-1

            # Pick the leader-gap for the correct driver at each frame.
            gap_d     = gap_leader[d_rows,     frame_range]   # [N]
            gap_ahead = gap_leader[ahead_rows, frame_range]   # [N]

            interval = gap_d - gap_ahead
            np.clip(interval, 0.0, None, out=interval)

            # Write results back; each (d_idx, frame) cell is written once.
            gap_interval[d_rows, frame_range] = interval

        # ----------------------------------------------------------------
        # 9 & 10.  Inject into frame dicts.
        #
        #     A reverse lookup table avoids repeated list.index() calls.
        # ----------------------------------------------------------------
        code_to_idx = {code: i for i, code in enumerate(driver_codes)}

        for i, frame in enumerate(self.frames):
            for code, pos in frame["drivers"].items():
                d = code_to_idx.get(code)
                if d is None:
                    continue
                pos["gap_to_leader"]    = float(gap_leader  [d, i])
                pos["gap_to_car_ahead"] = float(gap_interval[d, i])
                pos["lap"]              = int(recon_laps_dict[code][i])
                pos["dist"]             = float(projected_dict[code][i])
                pos["interp_time"]      = float(interp_time_matrix[d, i])

        elapsed = time.perf_counter() - t_wall_start
        print(
            f"✓ Gap engine: {n_drivers} drivers × {n_frames} frames "
            f"→ gaps precomputed in {elapsed:.3f}s"
        )

    def update_scaling(self, screen_w, screen_h):
        """
        Recalculates the scale and translation to fit the track 
        perfectly within the new screen dimensions while maintaining aspect ratio.
        """
        padding = 0.05
        # If a rotation is applied, we must compute the rotated bounds
        world_cx = (self.x_min + self.x_max) / 2
        world_cy = (self.y_min + self.y_max) / 2

        def _rotate_about_center(x, y):
            # Translate to centre, rotate, translate back
            tx = x - world_cx
            ty = y - world_cy
            rx = tx * self._cos_rot - ty * self._sin_rot
            ry = tx * self._sin_rot + ty * self._cos_rot
            return rx + world_cx, ry + world_cy

        # Build rotated extents from inner/outer world points
        rotated_points = []
        for x, y in self.world_inner_points:
            rotated_points.append(_rotate_about_center(x, y))
        for x, y in self.world_outer_points:
            rotated_points.append(_rotate_about_center(x, y))

        xs = [p[0] for p in rotated_points]
        ys = [p[1] for p in rotated_points]
        world_x_min = min(xs) if xs else self.x_min
        world_x_max = max(xs) if xs else self.x_max
        world_y_min = min(ys) if ys else self.y_min
        world_y_max = max(ys) if ys else self.y_max

        world_w = max(1.0, world_x_max - world_x_min)
        world_h = max(1.0, world_y_max - world_y_min)
        
        # Reserve left/right UI margins before applying padding so the track
        # never overlaps side UI elements (leaderboard, telemetry, legends).
        inner_w = max(1.0, screen_w - self.left_ui_margin - self.right_ui_margin)
        usable_w = inner_w * (1 - 2 * padding)
        usable_h = screen_h * (1 - 2 * padding)

        # Calculate scale to fit whichever dimension is the limiting factor
        scale_x = usable_w / world_w
        scale_y = usable_h / world_h
        self.world_scale = min(scale_x, scale_y)

        # Center the world in the screen (rotation done about original centre)
        # world_cx/world_cy are unchanged by rotation about centre
        # Center within the available inner area (left_ui_margin .. screen_w - right_ui_margin)
        screen_cx = self.left_ui_margin + inner_w / 2
        screen_cy = screen_h / 2

        self.tx = screen_cx - self.world_scale * world_cx
        self.ty = screen_cy - self.world_scale * world_cy

        # Update the polyline screen coordinates based on new scale
        self.screen_inner_points = [self.world_to_screen(x, y) for x, y in self.world_inner_points]
        self.screen_outer_points = [self.world_to_screen(x, y) for x, y in self.world_outer_points]

    def on_resize(self, width, height):
        """Called automatically by Arcade when window is resized."""
        super().on_resize(width, height)
        self.update_scaling(width, height)
        # notify components
        self.leaderboard_comp.x = max(20, self.width - self.right_ui_margin + 12)
        for c in (self.leaderboard_comp, self.weather_comp, self.legend_comp, self.driver_info_comp, self.progress_bar_comp, self.race_controls_comp):
            c.on_resize(self)
        
        # update persistent text positions
        self.lap_text.x = 20
        self.lap_text.y = self.height - 40
        self.time_text.x = 20
        self.time_text.y = self.height - 80
        self.status_text.x = 20
        self.status_text.y = self.height - 120

    def world_to_screen(self, x, y):
        # Rotate around the track centre (if rotation is set), then scale+translate
        world_cx = (self.x_min + self.x_max) / 2
        world_cy = (self.y_min + self.y_max) / 2

        if self._rot_rad:
            tx = x - world_cx
            ty = y - world_cy
            rx = tx * self._cos_rot - ty * self._sin_rot
            ry = tx * self._sin_rot + ty * self._cos_rot
            x, y = rx + world_cx, ry + world_cy

        sx = self.world_scale * x + self.tx
        sy = self.world_scale * y + self.ty
        return sx, sy

    def _format_wind_direction(self, degrees):
        if degrees is None:
            return "N/A"
        deg_norm = degrees % 360
        dirs = [
            "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
            "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW",
        ]
        idx = int((deg_norm / 22.5) + 0.5) % len(dirs)
        return dirs[idx]

    def on_draw(self):
        self.clear()

        # 1. Draw Background (stretched to fit new window size)
        if self.bg_texture:
            arcade.draw_lrbt_rectangle_textured(
                left=0, right=self.width,
                bottom=0, top=self.height,
                texture=self.bg_texture
            )

        # 2. Draw Track (using pre-calculated screen points)
        idx = min(int(self.frame_index), self.n_frames - 1)
        frame = self.frames[idx]
        current_time = frame["t"]
        current_track_status = "GREEN"
        for status in self.track_statuses:
            if status['start_time'] <= current_time and (status['end_time'] is None or current_time < status['end_time']):
                current_track_status = status['status']
                break

        # Map track status -> colour (R,G,B)
        STATUS_COLORS = {
            "GREEN": (150, 150, 150),    # normal grey
            "YELLOW": (220, 180,   0),   # caution
            "RED": (200,  30,  30),      # red-flag
            "VSC": (200, 130,  50),      # virtual safety car / amber-brown
            "SC": (180, 100,  30),       # safety car (darker brown)
        }
        track_color = STATUS_COLORS.get("GREEN", (150, 150, 150))

        if current_track_status == "2":
            track_color = STATUS_COLORS.get("YELLOW")
        elif current_track_status == "4":
            track_color = STATUS_COLORS.get("SC")
        elif current_track_status == "5":
            track_color = STATUS_COLORS.get("RED")
        elif current_track_status == "6" or current_track_status == "7":
            track_color = STATUS_COLORS.get("VSC")
            
        if len(self.screen_inner_points) > 1:
            arcade.draw_line_strip(self.screen_inner_points, track_color, 4)
        if len(self.screen_outer_points) > 1:
            arcade.draw_line_strip(self.screen_outer_points, track_color, 4)
        
        # 2.5 Draw DRS Zones (green segments on outer track edge)
        if hasattr(self, 'drs_zones') and self.drs_zones and self.toggle_drs_zones:
            drs_color = (0, 255, 0)  # Bright green for DRS zones
            
            for _, zone in enumerate(self.drs_zones):
                start_idx = zone["start"]["index"]
                end_idx = zone["end"]["index"]
                
                # Extract the outer track points for this DRS zone segment
                drs_outer_points = []
                for i in range(start_idx, min(end_idx + 1, len(self.x_outer))):
                    x = self.x_outer.iloc[i]
                    y = self.y_outer.iloc[i]
                    sx, sy = self.world_to_screen(x, y)
                    drs_outer_points.append((sx, sy))
                
                # Draw the DRS zone segment
                if len(drs_outer_points) > 1:
                    arcade.draw_line_strip(drs_outer_points, drs_color, 6)

        draw_finish_line(self)
        # 3. Draw Cars
        frame = self.frames[idx]
        
        # Get selected drivers list safely
        selected_drivers = getattr(self, "selected_drivers", [])
        if not selected_drivers and getattr(self, "selected_driver", None):
            selected_drivers = [self.selected_driver]

        for i, (code, pos) in enumerate(frame["drivers"].items()):
            sx, sy = self.world_to_screen(pos["x"], pos["y"])
            color = self.driver_colors.get(code, arcade.color.WHITE)
            
            is_selected = code in selected_drivers
            
            if self.show_driver_labels or is_selected:
                # Find closest point index on reference track (Optimized KD-Tree)
                _, idx = self.track_tree.query([pos["x"], pos["y"]])
                idx = int(idx)
                
                # Get normal vector in world space
                nx = self._ref_nx[idx]

                ny = self._ref_ny[idx]
                
                # Rotate normal to screen space
                if self._rot_rad:
                    snx = nx * self._cos_rot - ny * self._sin_rot
                    sny = nx * self._sin_rot + ny * self._cos_rot
                else:
                    snx, sny = nx, ny
                
                offset_dist = 45 if i % 2 == 0 else 75
                
                lx = sx + snx * offset_dist
                ly = sy + sny * offset_dist
                
                arcade.draw_line(sx, sy, lx, ly, color, 1)
                
                anchor_x = "left" if snx >= 0 else "right"
                text_padding = 3 if snx >= 0 else -3
                arcade.draw_text(code, lx + text_padding, ly, color, 10, anchor_x=anchor_x, anchor_y="center", bold=True)

            arcade.draw_circle_filled(sx, sy, 6, color)
        
        # 3b. Draw Safety Car (if active)
        sc_data = frame.get("safety_car")
        if sc_data is not None:
            sc_x = sc_data["x"]
            sc_y = sc_data["y"]
            sc_phase = sc_data.get("phase", "on_track")
            sc_alpha = sc_data.get("alpha", 1.0)
            
            sc_sx, sc_sy = self.world_to_screen(sc_x, sc_y)
            
            # Safety car color: bright orange/amber
            sc_base_color = (255, 165, 0)  # Orange
            
            # Calculate alpha for the car body
            body_alpha = int(255 * max(0.1, sc_alpha))
            sc_color_with_alpha = (*sc_base_color, body_alpha)
            
            # Pulsing glow effect during deploying/returning phases
            if sc_phase in ("deploying", "returning"):
                pulse = 0.5 + 0.5 * np.sin(time.time() * 8.0)  # Fast pulse
                glow_radius = 16 + pulse * 6
                glow_alpha = int(80 * sc_alpha * pulse)
                
                # Outer glow ring
                arcade.draw_circle_filled(sc_sx, sc_sy, glow_radius, (255, 200, 0, glow_alpha))
                arcade.draw_circle_outline(sc_sx, sc_sy, glow_radius + 2, (255, 100, 0, int(glow_alpha * 0.6)), 2)
                
                # Draw dashed trail line from pit to track position
                trail_alpha = int(120 * sc_alpha)
                trail_color = (255, 165, 0, trail_alpha)
                arcade.draw_circle_outline(sc_sx, sc_sy, 12, trail_color, 2)
            else:
                # Steady glow when on track
                arcade.draw_circle_filled(sc_sx, sc_sy, 14, (255, 165, 0, 40))
            
            # Draw SC body (larger than regular cars)
            arcade.draw_circle_filled(sc_sx, sc_sy, 8, sc_color_with_alpha)
            
            # Orange outline ring
            outline_alpha = int(255 * sc_alpha)
            arcade.draw_circle_outline(sc_sx, sc_sy, 9, (255, 100, 0, outline_alpha), 2)
            
            # "SC" label - always visible
            label_alpha = int(255 * max(0.3, sc_alpha))
            label_color = (255, 255, 255, label_alpha)
            arcade.draw_text(
                "SC", sc_sx + 14, sc_sy + 2, label_color, 11,
                anchor_x="left", anchor_y="center", bold=True
            )
            
            # Phase indicator text during transitions
            if sc_phase == "deploying":
                phase_text = "SC DEPLOYING"
                phase_color = (255, 200, 0, int(200 * sc_alpha))
                arcade.draw_text(
                    phase_text, sc_sx, sc_sy - 18, phase_color, 8,
                    anchor_x="center", anchor_y="top", bold=True
                )
            elif sc_phase == "returning":
                phase_text = "SC IN"
                phase_color = (255, 200, 0, int(200 * sc_alpha))
                arcade.draw_text(
                    phase_text, sc_sx, sc_sy - 18, phase_color, 8,
                    anchor_x="center", anchor_y="top", bold=True
                )
        
        # --- UI ELEMENTS (Dynamic Positioning) ---
        
        # Determine Leader info using projected along-track distance (more robust than dist)
        # Use the progress metric in metres for each driver and use that to order the leaderboard.
        driver_progress = {}
        for code, pos in frame["drivers"].items():
            # parse lap defensively
            lap_raw = pos.get("lap", 1)
            try:
                lap = int(lap_raw)
            except Exception:
                lap = 1

            # Project (x,y) to reference and combine with lap count
            projected_m = self._project_to_reference(pos.get("x", 0.0), pos.get("y", 0.0))

            # progress in metres since race start: (lap-1) * lap_length + projected_m
            progress_m = float((max(lap, 1) - 1) * self._ref_total_length + projected_m)

            driver_progress[code] = progress_m

        # Leader is the one with greatest progress_m
        if driver_progress:
            leader_code = max(driver_progress, key=lambda c: driver_progress[c])
            leader_lap = frame["drivers"][leader_code].get("lap", 1)
        else:
            leader_code = None
            leader_lap = 1

        # Time Calculation
        t = frame["t"]
        hours = int(t // 3600)
        minutes = int((t % 3600) // 60)
        seconds = int(t % 60)
        time_str = f"{hours:02}:{minutes:02}:{seconds:02}"

        # Format Lap String 
        lap_str = f"Lap: {leader_lap}"
        if self.total_laps is not None:
            lap_str += f"/{self.total_laps}"

        # Draw HUD - Top Left
        if self.visible_hud:
            self.lap_text.text = lap_str
            self.time_text.text = f"Race Time: {time_str} (x{self.playback_speed})"
            # default no status text
            self.status_text.text = ""
            # update status color and text if required
            if current_track_status == "2":
                self.status_text.text = "YELLOW FLAG"
                self.status_text.color = arcade.color.YELLOW
            elif current_track_status == "5":
                self.status_text.text = "RED FLAG"
                self.status_text.color = arcade.color.RED
            elif current_track_status == "6":
                self.status_text.text = "VIRTUAL SAFETY CAR"
                self.status_text.color = arcade.color.ORANGE
            elif current_track_status == "4":
                self.status_text.text = "SAFETY CAR"
                self.status_text.color = arcade.color.BROWN

            self.lap_text.draw()
            self.time_text.draw()
            if self.status_text.text:
                self.status_text.draw()

        # Weather component (set info then draw)
        weather_info = frame.get("weather") if frame else None
        self.weather_comp.set_info(weather_info)
        self.weather_comp.draw(self)
        # optionally expose weather_bottom for driver info layout
        self.weather_bottom = self.height - 170 - 130 if (weather_info or self.has_weather) else None

        # Draw leaderboard via component
        driver_list = []
        for code, pos in frame["drivers"].items():
            color = self.driver_colors.get(code, arcade.color.WHITE)
            progress_m = driver_progress.get(code, float(pos.get("dist", 0.0)))
            driver_list.append((code, color, pos, progress_m))
        driver_list.sort(key=lambda x: x[3], reverse=True)

        self.last_leaderboard_order = [c for c, _, _, _ in driver_list]
        self.leaderboard_comp.set_entries(driver_list)
        self.leaderboard_comp.draw(self)
        # expose rects for existing hit test compatibility if needed
        self.leaderboard_rects = self.leaderboard_comp.rects


        # Controls Legend - Bottom Left (keeps small offset from left UI edge)
        self.legend_comp.draw(self)
        
        # Selected driver info component
        self.driver_info_comp.draw(self)
        
        # Race Progress Bar with event markers (DNF, flags, leader changes)
        self.progress_bar_comp.draw(self)

        # Drivers Championship standings overlay (bottom-left, under weather)
        if self.show_drivers_championship:
            self.drivers_champ_comp.draw()

        # Constructors Championship standings overlay (bottom-left, under weather)
        if self.show_constructors_championship:
            self.constructors_champ_comp.draw()

        # Race playback control buttons
        self.race_controls_comp.draw(self)
        
        # Session info banner (top of screen)
        self.session_info_comp.draw(self)

        # Draw Controls popup box
        self.controls_popup_comp.draw(self)
        
        # Draw tooltips and overlays on top of everything
        self.progress_bar_comp.draw_overlays(self)
                    
    def on_update(self, delta_time: float):
        self.race_controls_comp.on_update(delta_time)
        
        seek_speed = 3.0 * max(1.0, self.playback_speed) # Multiplier for seeking speed, scales with current playback speed
        if self.is_rewinding:
            self.frame_index = max(0.0, self.frame_index - delta_time * FPS * seek_speed)
            self.race_controls_comp.flash_button('rewind')
        elif self.is_forwarding:
            self.frame_index = min(self.n_frames - 1, self.frame_index + delta_time * FPS * seek_speed)
            self.race_controls_comp.flash_button('forward')

        if self.paused:
            return

        self.frame_index += delta_time * FPS * self.playback_speed
        
        if self.frame_index >= self.n_frames:
            self.frame_index = float(self.n_frames - 1)

        frame = self.frames[int(self.frame_index)]

        current_lap = frame.get("lap", 1)

        self.drivers_champ_comp.update(current_lap)
        self.constructors_champ_comp.update(current_lap)
            
        # Broadcast telemetry state during playback (rate-limited)
        self._broadcast_telemetry_state(throttle=True)

    def on_key_press(self, symbol: int, modifiers: int):
        # Allow ESC to close window at any time
        if symbol == arcade.key.ESCAPE:
            arcade.close_window()
            return
        # Show Drivers Championship
        if symbol == arcade.key.C:
            self.show_drivers_championship = not self.show_drivers_championship
            self.show_constructors_championship = False

        # Show Constructors Championship
        if symbol == arcade.key.A:
            self.show_constructors_championship = not self.show_constructors_championship
            self.show_drivers_championship = False
        if symbol == arcade.key.SPACE:
            self.paused = not self.paused
            self._broadcast_telemetry_state()
            self.race_controls_comp.flash_button('play_pause')
        elif symbol == arcade.key.RIGHT:
            self.was_paused_before_hold = self.paused
            self.is_forwarding = True
            self.paused = True
        elif symbol == arcade.key.LEFT:
            self.was_paused_before_hold = self.paused
            self.is_rewinding = True
            self.paused = True
        elif symbol == arcade.key.UP:
            if self.playback_speed < PLAYBACK_SPEEDS[-1]:
                # Increase to next higher speed
                for spd in PLAYBACK_SPEEDS:
                    if spd > self.playback_speed:
                        self.playback_speed = spd
                        self._broadcast_telemetry_state()
                        break
            self.race_controls_comp.flash_button('speed_increase')
        elif symbol == arcade.key.DOWN:
            if self.playback_speed > PLAYBACK_SPEEDS[0]:
                # Decrease to next lower speed
                for spd in reversed(PLAYBACK_SPEEDS):
                    if spd < self.playback_speed:
                        self.playback_speed = spd
                        self._broadcast_telemetry_state()
                        break
            self.race_controls_comp.flash_button('speed_decrease')
        elif symbol == arcade.key.KEY_1:
            self.playback_speed = 0.5
            self._broadcast_telemetry_state()
            self.race_controls_comp.flash_button('speed_decrease')
        elif symbol == arcade.key.KEY_2:
            self.playback_speed = 1.0
            self._broadcast_telemetry_state()
            self.race_controls_comp.flash_button('speed_decrease')
        elif symbol == arcade.key.KEY_3:
            self.playback_speed = 2.0
            self._broadcast_telemetry_state()
            self.race_controls_comp.flash_button('speed_increase')
        elif symbol == arcade.key.KEY_4:
            self.playback_speed = 4.0
            self._broadcast_telemetry_state()
            self.race_controls_comp.flash_button('speed_increase')
        elif symbol == arcade.key.R:
            self.frame_index = 0.0
            self.playback_speed = 1.0
            self._broadcast_telemetry_state()
            # Clear degradation cache on restart
            if self.degradation_integrator:
                self.degradation_integrator.clear_cache()
            self.race_controls_comp.flash_button('rewind')
        elif symbol == arcade.key.D:
            self.toggle_drs_zones = not self.toggle_drs_zones
        elif symbol == arcade.key.L:
            self.show_driver_labels = not self.show_driver_labels
        elif symbol == arcade.key.H:
            # Toggle Controls popup with 'H' key — show anchored to bottom-left with 20px margin
            margin_x = 20
            margin_y = 20
            left_pos = float(margin_x)
            top_pos = float(margin_y + self.controls_popup_comp.height)
            if self.controls_popup_comp.visible:
                self.controls_popup_comp.hide()
            else:
                self.controls_popup_comp.show_over(left_pos, top_pos)
        elif symbol == arcade.key.B:
            self.progress_bar_comp.toggle_visibility() # toggle progress bar visibility
        elif symbol == arcade.key.I:
            self.session_info_comp.toggle_visibility() # toggle session info banner

    def on_key_release(self, symbol: int, modifiers: int):
        if symbol == arcade.key.RIGHT:
            self.is_forwarding = False
            self.paused = self.was_paused_before_hold
        elif symbol == arcade.key.LEFT:
            self.is_rewinding = False
            self.paused = self.was_paused_before_hold

    def on_mouse_release(self, x: float, y: float, button: int, modifiers: int):
        if self.is_forwarding or self.is_rewinding:
            self.is_forwarding = False
            self.is_rewinding = False
            self.paused = self.was_paused_before_hold

    def on_mouse_press(self, x: float, y: float, button: int, modifiers: int):
        # forward to components; stop at first that handled it
        if self.controls_popup_comp.on_mouse_press(self, x, y, button, modifiers):
            return
        if self.race_controls_comp.on_mouse_press(self, x, y, button, modifiers):
            return
        if self.progress_bar_comp.on_mouse_press(self, x, y, button, modifiers):
            return
        if self.leaderboard_comp.on_mouse_press(self, x, y, button, modifiers):
            if self.selected_driver:
                self.show_drivers_championship = False
                self.show_constructors_championship = False
            return
        if self.legend_comp.on_mouse_press(self, x, y, button, modifiers):
            return
        # default: clear selection if clicked elsewhere
        self.selected_driver = None
        
    def on_mouse_motion(self, x: float, y: float, dx: float, dy: float):
        """Handle mouse motion for hover effects on progress bar and controls."""
        self.progress_bar_comp.on_mouse_motion(self, x, y, dx, dy)
        self.race_controls_comp.on_mouse_motion(self, x, y, dx, dy)
        
    def close(self):
        """Clean up resources when window closes."""
        if hasattr(self, 'telemetry_stream') and self.telemetry_stream:
            print("Stopping telemetry stream server...")
            self.telemetry_stream.stop()
        super().close()
