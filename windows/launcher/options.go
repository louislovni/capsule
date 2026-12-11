package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strconv"
	"strings"
)

// gameOptions: the extras the old player's menu sets (host.ini beside Capsule.exe, its keys and defaults: main.c's
// hostSet), for the game played in this window: the "Options" panel over the game ("o <json>" to the page) changes them.
type gameOptions struct {
	BattleSprites bool `json:"battleSprites"` // animated battle pictures (a 5th-generation DS cart)
	DSWeather     bool `json:"dsWeather"`     // the DS's rain, snow and sand (a 4th-generation DS cart)
	DynWeather    bool `json:"dynWeather"`    // weather that comes and goes (with DS WEATHER)
	Nature        bool `json:"nature"`        // fireflies, shooting stars, mist, the rain heard
	Follower      bool `json:"follower"`      // the team's lead walks behind (a 4th-generation DS cart)
	Seasons       int  `json:"seasons"`       // 0 off, 1 the 5th generation's (each month), 2 the calendar's, 3-6 one, 7 every 20 minutes, 8 by area
	// drawn by the page (play.js's shader): LOOK 0 original, 2 CRT (1 smooth HD and 3 remaster are no longer: original);
	// WEATHER AND LIGHTS
	Look      int  `json:"look"`
	WeatherFx bool `json:"weatherFx"`
	// ZOOM (a GBA game's map, EXPAND): -2 / -1 more of the map, 0 as it fills the screen, 1 closer
	Zoom int `json:"zoom"`
	// DIFFICULTÉ (the GBA retail carts' trainers): 0 normal, 1 difficile, 2 extrême
	Difficulty int `json:"difficulty"`
	// VOLUME: the game's sound, 0 to 100 %, by 10
	Volume int `json:"volume"`
	// SON EN ACCÉLÉRÉ: the music and sounds at 1x while the game runs fast (Gen 3 games)
	FFSound bool `json:"ffSound"`
	// SPRITES EN ACCÉLÉRÉ: the animated battle pictures at 1x while the game runs fast
	FFSprites bool `json:"ffSprites"`
	// ÉCRAN TACTILE EN PETIT (a DS game): the touch screen small in the bottom right corner, not one screen
	DSSmall bool `json:"dsSmall"`
	// QUALITÉ 3D (a 3DS game): its 3D drawn at 1x (its own), 2x or 3x; from the game's next start
	Res3DS int `json:"res3ds"`
	// the carts found in roms/ (read only)
	HaveBW   bool `json:"haveBW"`
	HaveHGSS bool `json:"haveHGSS"`
}

var optionKeys = []string{"battle_sprites", "ds_weather", "dyn_weather", "nature", "follower", "seasons", "look", "weather_fx", "zoom", "difficulty", "volume", "ff_sound", "ff_sprites", "ds_small", "res3ds"}

// loadOptions: host.ini's values (main.c's defaults for those missing).
func loadOptions(dir string) gameOptions {
	o := gameOptions{BattleSprites: true, DSWeather: true, DynWeather: true, Nature: true, Follower: true, Seasons: 1, WeatherFx: true, Volume: 100, FFSound: true, FFSprites: true, Res3DS: 1}
	d, _ := os.ReadFile(filepath.Join(dir, "host.ini"))
	for _, line := range strings.Split(string(d), "\n") {
		k, v, ok := strings.Cut(strings.TrimSpace(line), "=")
		if !ok {
			continue
		}
		n, err := strconv.Atoi(v)
		if err != nil {
			continue
		}
		switch k {
		case "battle_sprites":
			o.BattleSprites = n != 0
		case "ds_weather":
			o.DSWeather = n != 0
		case "dyn_weather":
			o.DynWeather = n != 0
		case "nature":
			o.Nature = n != 0
		case "follower":
			o.Follower = n != 0
		case "seasons":
			if n >= 0 && n <= 8 {
				o.Seasons = n
			}
		case "look":
			if n == 0 || n == 2 {
				o.Look = n
			}
		case "weather_fx":
			o.WeatherFx = n != 0
		case "zoom":
			if n >= -5 && n <= 1 {
				o.Zoom = n
			}
		case "difficulty":
			if n >= 0 && n <= 2 {
				o.Difficulty = n
			}
		case "volume":
			if n >= 0 && n <= 100 {
				o.Volume = n
			}
		case "ff_sound":
			o.FFSound = n != 0
		case "ff_sprites":
			o.FFSprites = n != 0
		case "ds_small":
			o.DSSmall = n != 0
		case "res3ds":
			if n >= 1 && n <= 3 {
				o.Res3DS = n
			}
		}
	}
	return o
}

func b2s(b bool) string { return strconv.Itoa(b2i(b)) }

// save: these keys in host.ini, its other lines kept (the old player's keys, hotkeys...).
func (o gameOptions) save(dir string) {
	path := filepath.Join(dir, "host.ini")
	d, _ := os.ReadFile(path)
	vals := map[string]string{"battle_sprites": b2s(o.BattleSprites), "ds_weather": b2s(o.DSWeather), "dyn_weather": b2s(o.DynWeather),
		"nature": b2s(o.Nature), "follower": b2s(o.Follower), "seasons": strconv.Itoa(o.Seasons), "look": strconv.Itoa(o.Look),
		"weather_fx": b2s(o.WeatherFx), "zoom": strconv.Itoa(o.Zoom), "difficulty": strconv.Itoa(o.Difficulty), "volume": strconv.Itoa(o.Volume),
		"ff_sound": b2s(o.FFSound), "ff_sprites": b2s(o.FFSprites), "ds_small": b2s(o.DSSmall), "res3ds": strconv.Itoa(o.Res3DS)}
	var out []string
	seen := map[string]bool{}
	for _, line := range strings.Split(strings.TrimRight(string(d), "\n"), "\n") {
		if line == "" {
			continue
		}
		k, _, _ := strings.Cut(line, "=")
		if v, ok := vals[k]; ok {
			line = k + "=" + v
			seen[k] = true
		}
		out = append(out, line)
	}
	for _, k := range optionKeys {
		if !seen[k] {
			out = append(out, k+"="+vals[k])
		}
	}
	os.WriteFile(path, []byte(strings.Join(out, "\n")+"\n"), 0o644)
}

// set: one option from the page ("battleSprites 1", "seasons 2"); false when unknown.
func (o *gameOptions) set(key string, v int) bool {
	switch key {
	case "battleSprites":
		o.BattleSprites = v != 0
	case "dsWeather":
		o.DSWeather = v != 0
	case "dynWeather":
		o.DynWeather = v != 0
	case "nature":
		o.Nature = v != 0
	case "follower":
		o.Follower = v != 0
	case "seasons":
		if v < 0 || v > 8 {
			return false
		}
		o.Seasons = v
	case "look":
		if v != 0 && v != 2 {
			return false
		}
		o.Look = v
	case "weatherFx":
		o.WeatherFx = v != 0
	case "zoom":
		if v < -5 || v > 1 { // (-3 to -5: a DS game's farthest, its corners drawn too on a computer)
			return false
		}
		o.Zoom = v
	case "difficulty":
		if v < 0 || v > 2 {
			return false
		}
		o.Difficulty = v
	case "volume":
		if v < 0 || v > 100 {
			return false
		}
		o.Volume = v
	case "ffSound":
		o.FFSound = v != 0
	case "ffSprites":
		o.FFSprites = v != 0
	case "dsSmall":
		o.DSSmall = v != 0
	case "res3ds":
		if v < 1 || v > 3 {
			return false
		}
		o.Res3DS = v
	case "preset":
		// PRÉRÉGLAGE GRAPHIQUE (the phones' same three): the look and every effect at once
		switch v {
		case 0: // Performance
			o.Look, o.WeatherFx, o.BattleSprites, o.DSWeather, o.DynWeather, o.Nature, o.Seasons, o.Follower = 0, false, false, false, false, false, 0, false
		case 1: // Équilibré
			o.Look, o.WeatherFx, o.BattleSprites, o.DSWeather, o.DynWeather, o.Nature, o.Seasons, o.Follower = 0, true, true, true, false, false, 0, true
		case 2: // Graphismes et effets
			o.Look, o.WeatherFx, o.BattleSprites, o.DSWeather, o.DynWeather, o.Nature, o.Seasons, o.Follower = 0, true, true, true, true, true, 1, true
		default:
			return false
		}
	default:
		return false
	}
	return true
}

func (o gameOptions) note() string {
	b, _ := json.Marshal(o)
	return "o " + string(b)
}

// findCart: the first .nds in dir whose header's game code starts with "I" + [series] and whose region letter is one of
// [kinds] (the old player's fx_find_bw / fx_find_hgss): "" when none.
func findCart(dir string, series byte, kinds string) string {
	entries, _ := os.ReadDir(dir)
	for _, e := range entries {
		if e.IsDir() || !strings.EqualFold(filepath.Ext(e.Name()), ".nds") {
			continue
		}
		path := filepath.Join(dir, e.Name())
		f, err := os.Open(path)
		if err != nil {
			continue
		}
		h := make([]byte, 16)
		n, _ := f.Read(h)
		f.Close()
		if n == 16 && h[0xC] == 'I' && h[0xD] == series && h[0xE] != 0 && strings.IndexByte(kinds, h[0xE]) >= 0 {
			return path
		}
	}
	return ""
}

// applyOptions: the extras on the core, from the carts in roms/ (as the old player's battle_sprites_follow and
// ambience_follow: DYNAMIC WEATHER is drawn with DS WEATHER's cart, and only while DS WEATHER is on).
func applyOptions(core gameCore, o *gameOptions, roms string) {
	bw, hgss := findCart(roms, 'R', "BAED"), findCart(roms, 'P', "KG")
	o.HaveBW, o.HaveHGSS = bw != "", hgss != ""
	pick := func(on bool, cart string) string {
		if on {
			return cart
		}
		return ""
	}
	core.battleSprites(pick(o.BattleSprites, bw))
	core.weatherCart(pick(o.DSWeather, hgss))
	core.ambience(o.DSWeather, o.Seasons)
	core.dynamicWeather(o.DynWeather)
	core.nature(o.Nature)
	core.follower(pick(o.Follower, hgss))
	core.zoom(o.Zoom)
	core.difficulty(o.Difficulty)
	core.dsLayout(o.DSSmall)
}

// RÉGLAGES PAR JEU: each game's own graphics, difficulty and 3DS quality, for the account signed in
// (capsule/reglages/<account>/<game>.json); host.ini takes them as the game starts. None yet: the page asks ("g ask").
type gameSettings struct {
	Look          int  `json:"look"`
	WeatherFx     bool `json:"weatherFx"`
	BattleSprites bool `json:"battleSprites"`
	DSWeather     bool `json:"dsWeather"`
	DynWeather    bool `json:"dynWeather"`
	Nature        bool `json:"nature"`
	Seasons       int  `json:"seasons"`
	Follower      bool `json:"follower"`
	Zoom          int  `json:"zoom"`
	Difficulty    int  `json:"difficulty"`
	FFSound       bool `json:"ffSound"`
	FFSprites     bool `json:"ffSprites"`
	DSSmall       bool `json:"dsSmall"`
	Res3DS        int  `json:"res3ds"`
}

func gameSettingsPath(dir, file string) string {
	who := activeAccount(dir)
	if who == "" {
		who = "local"
	}
	return filepath.Join(dir, "capsule", "reglages", who, file+".json")
}

// loadGameSettings: the game's own into o (false: none yet)
func loadGameSettings(dir, file string, o *gameOptions) bool {
	d, err := os.ReadFile(gameSettingsPath(dir, file))
	if err != nil {
		return false
	}
	s := gameSettings{Res3DS: 1}
	if json.Unmarshal(d, &s) != nil {
		return false
	}
	o.Look, o.WeatherFx, o.BattleSprites, o.DSWeather, o.DynWeather = s.Look, s.WeatherFx, s.BattleSprites, s.DSWeather, s.DynWeather
	o.Nature, o.Seasons, o.Follower, o.Zoom, o.Difficulty = s.Nature, s.Seasons, s.Follower, s.Zoom, s.Difficulty
	o.FFSound, o.FFSprites, o.DSSmall, o.Res3DS = s.FFSound, s.FFSprites, s.DSSmall, s.Res3DS
	if o.Res3DS < 1 || o.Res3DS > 3 {
		o.Res3DS = 1
	}
	return true
}

func (o gameOptions) saveGame(dir, file string) {
	s := gameSettings{o.Look, o.WeatherFx, o.BattleSprites, o.DSWeather, o.DynWeather, o.Nature, o.Seasons, o.Follower,
		o.Zoom, o.Difficulty, o.FFSound, o.FFSprites, o.DSSmall, o.Res3DS}
	d, _ := json.MarshalIndent(s, "", "  ")
	path := gameSettingsPath(dir, file)
	os.MkdirAll(filepath.Dir(path), 0o755)
	os.WriteFile(path, d, 0o644)
}
