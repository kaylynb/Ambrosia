# Takes the README's pictures in docs/images again, from the game and the editor. Run it through the
# build tool, which finds the programs: `nu x.nu screenshots [name...]`.
#
# Needs ImageMagick's `magick` and the game data. Each scene is a hidden automated run with a fixed
# seed and settings of its own, so it neither reads nor changes yours, and the same build, game
# data and machine give the same file (but for the editor, whose view animates by the clock). BUILD.md describes the steps.

const ROOT = path self ..
const IMAGES = $ROOT | path join "docs" "images"
# ImageMagick reads a backslash in a font's path as an escape.
const FONT = $ROOT | path join "vendor" "imgui" "misc" "fonts" "Roboto-Medium.ttf" | str replace --all '\' '/'
const DISPLAY = "exec set ini:Ambrosia.Display"
const VIDEO = "exec set ini:Engine.Engine.ViewportManager"
const GRAPHICS = "exec set ini:Ambrosia.Graphics"
# The belt and layout pictures: Liberty Island's dock, looking at the statue and the city.
const ISLAND = "01_NYC_UNATCOIsland"
const LOSSLESS = ["-define" "webp:lossless=true"]
const LOSSY = ["-quality" "92"]

const NAMES = [autologin controller-layout conversation-text dented flashlight frame-timing-water keypad radial-menu]

def main [
    --ambrosia: path    # the game
    --dented: path      # the editor
    ...names: string    # pictures to take, without .webp (default: all)
] {
    let unknown = $names | where {|name| $name not-in $NAMES }
    if ($unknown | is-not-empty) {
        fail $"no picture named ($unknown | str join ', '); there are ($NAMES | str join ', ')"
    }
    if (which magick | is-empty) {
        fail "ImageMagick's magick was not found; install ImageMagick"
    }
    let temp = mktemp -d
    let run = {temp: $temp, ambrosia: $ambrosia, dented: $dented}
    try {
        for name in (if ($names | is-empty) { $NAMES } else { $names }) {
            print $"== ($name)"
            match $name {
                "autologin" => (autologin $run)
                "controller-layout" => (controller-layout $run)
                "conversation-text" => (conversation-text $run)
                "dented" => (dented-street $run)
                "flashlight" => (flashlight $run)
                "frame-timing-water" => (frame-timing-water $run)
                "keypad" => (keypad $run)
                "radial-menu" => (radial-menu $run)
            }
        }
    } catch {|err|
        rm -rf $temp
        fail $err.msg
    }
    rm -rf $temp
}

# Manderley's computer, whose login the player has read in a datacube.
def autologin [run: record] {
    let shot = game $run "01_NYC_UNATCOHQ" [
        "known text:01_Datacube01" "wait 30" "pad ls" "wait 5" "frob ComputerPersonal0" "wait 90"
    ]
    save-picture "autologin" [$shot "-crop" "380x260+450+250" "+repage" ...$LOSSLESS]
}

# The player stands at the keypad, as near as the railing lets them, and uses it, so it has to be what
# they are looking at.
def keypad [run: record] {
    let shot = game $run "00_Training" [
        "known text:00_Datacube01" "wait 30" "pad ls" "wait 5" "camera at 1930 922 -100 65000 2150" "wait 20"
        "pad a" "wait 60"
    ] --options ["--no-mission-script" "--no-triggers"]
    save-picture "keypad" [$shot "-crop" "380x260+450+250" "+repage" ...$LOSSLESS]
}

def controller-layout [run: record] {
    let shot = game $run $ISLAND [
        "wait 60" "pad ls" "wait 5" "menu DeusEx.MenuScreenControllerLayout" "wait 60"
    ]
    save-picture "controller-layout" [$shot "-gravity" "center" "-crop" "656x428+0+0" "+repage" ...$LOSSLESS]
}

# Paul Denton's first conversation on Liberty Island, at the original size, at X-Large and at
# X-Large with the sharp Roboto font at the full screen resolution.
def conversation-text [run: record] {
    let sides = [[name label text sharp]; [original "Original size" 0 false] [xlarge "X-Large" 3 false] [sharp "X-Large, Sharp font" 3 true]] | each {|side|
        let shot = game $run $ISLAND [
            $"($DISPLAY) TextSize ($side.text)" $"($DISPLAY) SharpFont ($side.sharp)"
            "wait 30" "frob PaulDenton0" "wait 150"
        ] --name $"conversation-text-($side.name)"
        ["(" $shot ...(label $side.label 34 "+0+12") ")"]
    } | flatten
    save-picture "conversation-text" ["-delay" "250" ...$sides "-loop" "0" ...$LOSSY]
}

# The belt's slices count from 0 at the top, clockwise, and a d-pad press assigns the open slice.
def radial-menu [run: record] {
    let slots = [[wheel button]; ["belt 4" up] ["belt 8" left] ["belt 2" right] ["augs 0" down]]
        | each {|slot| [$"radial ($slot.wheel)" "wait 20" $"pad ($slot.button)" "wait 5" "radial off" "wait 5"] }
        | flatten
    let shot = game $run $ISLAND [
        "wait 60" "exec loadout" "wait 10" "pad ls" "wait 10" ...$slots
        # The item messages go away.
        "wait 400" "radial belt 1" "wait 30"
    ]
    save-picture "radial-menu" [$shot ...$LOSSY]
}

# The training level's dark room, with its light switch off and no Infolink message about it.
def flashlight [run: record] {
    let frames = [[label beam]; [Original False] [Beam True]] | each {|side|
        let shot = game $run "00_Training" [
            "wait 60" "exec AllEnergy" $"($GRAPHICS) FlashlightBeam ($side.beam)"
            "press F12" "release F12" "camera at 4700 520 -140 0 16384" "wait 300"
        ] --name $side.label --options ["--no-mission-script" "--no-triggers"]
        ["(" $shot "-resize" "960x540" ...(label $side.label 34 "+0+12") ")"]
    } | flatten
    save-picture "flashlight" ["-delay" "150" ...$frames "-loop" "0" ...$LOSSY]
}

# A buoy off Liberty Island at 144 frames a second, every sixth frame kept, so it plays at the speed
# it has in the game.
def frame-timing-water [run: record] {
    let sides = [[label original]; [Original True] [Ambrosia False]] | each {|side|
        let prefix = $run.temp | path join $side.label
        let shots = 0..<48 | each {|i| [$"shot ($prefix)-($i | fill -a right -c '0' -w 2).bmp" "wait 6"] } | flatten
        game $run $ISLAND [
            "wait 60" "cheats" "exec DebugOverlay render-hud off" $"($VIDEO) Brightness 1.0"
            $"($GRAPHICS) OriginalFrameTiming ($side.original)" "camera at -2650 10840 -190 53000 30768" "wait 288" ...$shots
        ] --name $side.label --options ["--fps" "144" "--width" "360" "--height" "270"]
        glob $"($prefix | str replace --all '\' '/')-*.bmp" | sort
    }
    save-picture "frame-timing-water" [
        "-delay" "42x1000"
        "(" ...$sides.0 "-background" "black" "-extent" "720x270" ")" "null:" "(" ...$sides.1 ")"
        # It is night there; lighter, the water shows.
        "-geometry" "+360+0" "-layers" "composite" "-level" "12%,50%"
        ...(label "Original" 24 "-180+6") ...(label "Ambrosia" 24 "+180+6") "-loop" "0" "-quality" "65" "-define" "webp:method=6"
    ]
}

def dented-street [run: record] {
    let shot = capture $run $run.dented "06_HongKong_WanChai_Street" [
        "wait 30" "exec selectclass PlayerStart" "wait 10"
    ] "dented" ["--width" "1600" "--height" "900"]
    save-picture "dented" [$shot ...$LOSSY]
}

# Runs the game from the map's first frame, with Xbox prompts whatever controller is connected, and
# gives the picture of its last.
def game [run: record, map: string, steps: list<string>, --name: string = "shot", --options: list<string> = []] {
    capture $run $run.ambrosia $map (["wait loaded" "exec set ini:Ambrosia.Gamepad ButtonPrompts 0"] ++ $steps) $name (["--seed" "1"] ++ $options)
}

def capture [run: record, program: string, map: string, steps: list<string>, name: string, options: list<string>] {
    let out = $run.temp | path join $"($name).bmp"
    let user = $run.temp | path join "user"
    # Settings start at their defaults in every run.
    rm -rf $out $user
    mkdir $user
    let script = $run.temp | path join "steps.txt"
    $steps ++ [$"shot ($out)" "quit"] | str join "\n" | save -f $script
    let result = with-env {XDG_DATA_HOME: $user} {
        ^$program $map "--hidden" "--script" $script ...$options | complete
    }
    if $result.exit_code != 0 or not ($out | path exists) {
        print -e $result.stderr
        error make {msg: $"($program | path basename) took no picture of ($map)"}
    }
    $out
}

def label [text: string, size: int, offset: string] {
    let font = ["-font" $FONT "-pointsize" ($size | into string) "-gravity" "north"]
    # The outline, then the letters over it.
    $font ++ ["-fill" "black" "-stroke" "black" "-strokewidth" "4" "-annotate" $offset $text
        "-fill" "white" "-stroke" "none" "-annotate" $offset $text]
}

def save-picture [name: string, args: list<string>] {
    let out = $IMAGES | path join $"($name).webp"
    let result = ^magick ...$args "-strip" $out | complete
    # It only warns about a font it cannot read, and draws with another.
    if $result.exit_code != 0 or ($result.stderr | is-not-empty) {
        error make {msg: $"magick failed on ($name): ($result.stderr)"}
    }
}

def fail [message: string] {
    print -e $"screenshots: ($message)"
    exit 1
}
