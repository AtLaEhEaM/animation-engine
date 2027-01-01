#include "core/codes.h"

namespace ae {

const std::vector<Code>& codes() {
    static const std::vector<Code> all = {
        // Format
        {"E_JSON_SYNTAX", "A file is not valid JSON, repeats a key, or is nested too deeply.", "Go to the line and column given. Often a comma is missing or one too many."},
        {"E_SCHEMA", "A field is missing, unknown, or of the wrong type or form.", "Compare the field at \"pointer\" with \"animator schema export project\" or \"timeline\"."},
        {"E_SCHEMA_VERSION", "The file was written for a version this engine cannot read.", "Use the version in \"allowed_values\", or \"animator project migrate\" for an older project."},
        // Names
        {"E_ID_DUPLICATE", "Two things have the same ID. Environment objects such as \"desk\" count too, and \"camera\" is reserved.", "Rename one of them."},
        {"E_REF_UNKNOWN", "A name does not exist: an object, part, stage, mark, preset, style, timeline item or chunk.", "Take a name from \"allowed_values\"."},
        {"E_PROPERTY_UNKNOWN", "The target has no property with this path.", "See \"animator capabilities --section object_types\"."},
        {"E_ACTION_UNKNOWN", "The target cannot do this action.", "See \"animator character actions <id>\" or \"animator capabilities --section components\"."},
        {"E_COMPONENT_UNKNOWN", "There is no technical visual with this ID.", "See \"animator capabilities --section components\"."},
        {"E_PARENT_CYCLE", "Objects are parents of each other, or parents are nested more than 32 deep.", "Take \"parent\" off one of them."},
        // Values
        {"E_VALUE_TYPE", "The value is of the wrong type for the property, or the interpolation does not work for it.", "The message says what the property needs."},
        {"E_VALUE_RANGE", "The value is too small or too large.", "The message gives the limits."},
        {"E_PARAMS", "A parameter of an operation, action, effect or component is missing, unknown or wrong.", "Compare with its params_schema in the capability manifest."},
        {"E_COMPONENT_STATE", "An action makes no sense at that moment, such as freeing a block that is already free.", "Check the order of the component's clips. To show the mistake on purpose, set \"allow_invalid\"."},
        {"E_MATH_UNSUPPORTED", "The formula uses LaTeX that the engine does not know.", "Rewrite it with the commands listed for diagram.math."},
        // Time
        {"E_TIME_REF_CYCLE", "Items take their start times from each other in a circle.", "Give one of them a \"start_ms\"."},
        {"E_CLIP_OUT_OF_RANGE", "A clip or line starts before 0 or ends after the timeline.", "Shorten or move it, or raise \"duration_ms\" and the last chunk's end."},
        {"E_CLIP_OVERLAP", "Two clips change the same property at the same time.", "End the first where the second starts. Touching is fine."},
        {"E_CHANNEL_CONFLICT", "Two actions of one character need the same part of the body at the same time.", "Move one, or use another arm or tentacle."},
        {"E_CHUNK_COVERAGE", "The chunks leave a gap, overlap, or do not cover the timeline.", "Start each chunk where the one before it ends, from 0 to \"duration_ms\"."},
        {"E_SHOT_COVERAGE", "The first shot does not start at 0, two shots start together, or a transition is longer than its shot.", "Start the first shot at 0 and put the others in order."},
        {"E_CAMERA_CROSSES_SHOT", "A camera clip goes on into the next shot.", "End it with the shot. Every shot starts from its own preset."},
        {"E_PRESET_STAGE_MISMATCH", "The stage's environment has no such camera preset.", "Take a preset from \"allowed_values\", or see \"animator scene list\"."},
        {"E_DURATION_LIMIT", "The video is shorter or longer than \"export\" allows.", "Change the timeline, or \"min_duration_ms\" and \"max_duration_ms\"."},
        // Media
        {"E_ASSET_UNKNOWN", "The library has no such asset or version, or the project does not pin it under \"assets\".", "See \"animator assets list\", and add the asset to the project's \"assets\"."},
        {"E_ASSET_MISSING", "A media file is not where it should be.", "For a voice file, make it. For a library file, restore the assets folder."},
        {"E_ASSET_HASH", "A file is not the one that was approved, or word times belong to another recording.", "Align the voice line again, or restore the library file."},
        {"E_ASSET_FORMAT", "A file cannot be read, or is of the wrong kind for its use.", "Use PNG for pictures, WAV or OGG for sound, and WAV for voices."},
        {"E_AUDIO_DURATION", "A dialogue line's \"duration_ms\" is not the length of its recording.", "Copy the length from the message."},
        {"E_DIALOGUE_OVERLAP", "Two lines are spoken at the same time.", "Start the second after the first ends."},
        {"E_GLYPH_MISSING", "The font has no character for something in the text.", "Use other characters. Emoji are not supported."},
        // Running
        {"E_PATH_FORBIDDEN", "A path leads outside the workspace or project, or has a name that Windows reserves.", "Use a folder in the workspace and relative paths inside the project."},
        {"E_NOT_PERMITTED", "The engine was started without the access class that this needs.", "Ask the person who started it. Do not work around it."},
        {"E_IO", "A file or folder is missing, is in the way, or cannot be read or written.", "Check the path, whether another program has the file open, and the free space."},
        {"E_BUSY", "This engine process already renders a video.", "Wait for it, or stop it with render.cancel."},
        {"E_FFMPEG", "FFmpeg is missing or failed.", "Run \"python tools/get_ffmpeg.py\" if it is missing. Otherwise the message has FFmpeg's own words."},
        {"E_VERIFY", "The finished file is not what it should be, so it was thrown away.", "Render again. If it repeats, report it with the message."},
        {"E_CANCELLED", "The render was stopped on request. Finished chunks are kept.", "Start it again to go on."},
        {"E_GPU", "The graphics card failed or is not there.", "Render again, or use --renderer cpu."},
        {"E_INTERNAL", "A mistake in the engine.", "Report it with the message. Changing the project may avoid it."},
        // Warnings
        {"W_NO_GPU", "The CPU draws, because there is no usable graphics card. The picture is the same.", "Nothing needs to be done."},
        {"W_NO_FILTERS", "The project has filters, but the CPU draws, and filters need a graphics card. The picture is drawn without them.", "Use a computer with a graphics card, or take \"filters\" out of the project."},
        {"W_ENCODER_FALLBACK", "The graphics card could not encode the video, so the CPU did.", "Nothing needs to be done."},
        {"W_LOUDNESS", "The mix is not as loud as the project asks.", "Raise or lower the gain of the loudest sounds."},
        {"W_TEXT_TOO_SMALL", "A text is under 24 pixels high in the finished picture and hard to read.", "Make it larger, or show it with a closer camera."},
        {"W_OUTSIDE_SAFE_AREA", "Text or a diagram comes within 5% of the edge of the picture.", "Move it towards the middle or make it smaller."},
        {"W_UNNATURAL_SPEED", "A character travels faster or slower than looks natural.", "Change the duration of the clip."},
        {"W_CHARACTER_COVERS_CONTENT", "A character stands in front of something that should be read, for longer than half a second.", "Move one of them."},
        {"W_AUDIO_CLIPPING", "The limiter turns the sound down so much that it can be heard.", "Lower the loudest sounds."},
        {"W_ASSET_DEPRECATED", "The project uses an asset version that has been replaced.", "Pin the newer version."},
        {"W_LONG_STILL", "The picture does not change at all for more than 1.5 seconds.", "Add movement, such as a slow zoom_to, or shorten the part."}};
    return all;
}

}  // namespace ae
