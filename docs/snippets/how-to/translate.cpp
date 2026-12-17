import aqr;
import std;

int main(int, char**) {
    // --8<-- [start:messages]
    const aqr::signal count = 3;
    const aqr::signal name = std::string("Ada");

    const auto content =
        aqr::column(
            aqr::label(aqr::tr("Hello, {0}!", name)),
            aqr::label(aqr::trn("{0} file selected", "{0} files selected", count)),
            aqr::button(aqr::trc("verb", "Open")).on_click([count] { count += 1; })
        )
            .spacing(8);
    // --8<-- [end:messages]

    return aqr::run(aqr::window(content).title(aqr::tr("Files")));
}
