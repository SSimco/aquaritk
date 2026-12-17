import aqr;
import aqr.web.servo;
import std;

namespace {

constexpr std::string_view sample = R"HTML(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Servo demo</title>
<style>
  body {
    margin: 0;
    padding: clamp(1rem, 5vw, 2.5rem);
    background: #edf5f2;
    color: #15362d;
    font: 16px/1.5 system-ui, sans-serif;
  }
  main { max-width: 36rem; margin: auto; }
  h1 { margin: 0; font-size: clamp(1.5rem, 4vw, 2.25rem); }
  label { display: block; margin-bottom: .35rem; font-weight: 600; }
  input, button {
    box-sizing: border-box;
    padding: .5rem .75rem;
    border: 1px solid #77958b;
    border-radius: .375rem;
    font: inherit;
  }
  input { width: 100%; background: white; color: inherit; }
  button { background: #205849; color: white; cursor: pointer; }
  .controls { display: flex; flex-wrap: wrap; align-items: center; gap: .75rem; margin-top: 1rem; }
</style>
<main>
  <h1>Read page state</h1>
  <p>Edit the message or click the button, then use Run JavaScript to read the values.</p>
  <label for="message">Message</label>
  <input id="message" value="Hello from Servo">
  <div class="controls">
    <button id="increment" type="button">Count a click</button>
    <span>Clicks <output id="count">0</output></span>
  </div>
</main>
<script>
  const message = document.getElementById("message");
  const count = document.getElementById("count");
  let clicks = 0;
  document.getElementById("increment").addEventListener("click", () => {
    count.value = String(++clicks);
  });
  window.servoDemoState = () => ({ message: message.value, clicks });
</script>
</html>)HTML";

}

int main(int argc, char** argv) {
    using namespace aqr;
    const auto engine = create_servo_engine();

    if (!engine) {
        std::println(std::cerr, "Can't start Servo: {}", engine.error());
        return 1;
    }

    const web_view_controller page;
    const signal script = std::string("window.servoDemoState?.() ?? document.title");
    const signal output = std::string("Run JavaScript to see the result.");
    const auto evaluate = [page, output](const std::string& expression) {
        output.set("Evaluating…");
        page.evaluate(expression, [output](script_result result) {
            if (result) {
                output.set(std::move(*result));
            } else {
                output.set("Error: " + result.error());
            }
        });
    };

    bool failed = false;
    auto view = web_view(*engine).controller(page).on_error([&](std::string_view error) {
        std::println(std::cerr, "Can't open the Servo page: {}", error);
        failed = true;
        quit();
    });

    if (argc > 1) {
        view = view.source(std::string(argv[1]));
    } else {
        view = view.with_effect([page] { page.load_html(sample); });
    }

    const auto controls = row(
        layout_item(text_input(script).placeholder("JavaScript expression").on_submit(evaluate)).stretch(1),
        button("Run JavaScript").on_click([script, evaluate] { evaluate(script()); })
    ).spacing(8);
    const auto content = column(
        controls,
        layout_item(view).stretch(1),
        group_box("Result", scroll_view(label(output).wrap().selectable())).height(112)
    )
                             .spacing(8)
                             .padding(insets::uniform(8));

    const int result = run(window(content).title("Servo web view").size(size{860, 600}));
    return failed ? 1 : result;
}
