import aqr;

int main(int, char**) {
    const auto shown =
        aqr::window(aqr::label("Hello, world!"))
            .title("Hello")
            .size(aqr::size{400, 200});
    return aqr::run(shown);
}
