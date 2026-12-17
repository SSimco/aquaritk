import aqr;

// --8<-- [start:main]
int main(int, char**) {
    const auto content = aqr::label("Nothing to do yet.");
    const auto shown =
        aqr::window(content)
            .title("Tasks")
            .size(aqr::size{420, 480});
    return aqr::run(shown);
}
// --8<-- [end:main]
