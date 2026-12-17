import aqr;
import std;

// --8<-- [start:error-label]
aqr::element error_text(std::function<std::string()> message, aqr::signal<bool> shown) {
    const auto error_style = [] {
        const aqr::color red = aqr::current_theme().colors.error;
        return aqr::label_style{.text = {.fill = red}};
    };

    return aqr::label([message] { return message(); })
        .style(error_style)
        .visible([message, shown] { return shown() && !message().empty(); });
}
// --8<-- [end:error-label]

int main(int, char**) {
    // --8<-- [start:state]
    const aqr::signal name = std::string();
    const aqr::signal email = std::string();
    const aqr::signal size = std::string("Medium");
    const aqr::signal quantity = 1;
    const aqr::signal<std::optional<std::chrono::year_month_day>> delivery{std::nullopt};
    const aqr::signal attempted = false;
    const aqr::signal result = std::string();
    // --8<-- [end:state]

    // --8<-- [start:validation]
    const auto name_error = [name] {
        return std::string(name().empty() ? "Enter your name." : "");
    };
    const auto email_error = [email] {
        return std::string(email().contains('@') ? "" : "Enter an email address.");
    };
    const auto delivery_error = [delivery] {
        return std::string(delivery() ? "" : "Choose a delivery day.");
    };

    const auto valid = aqr::computed([=] {
        return name_error().empty() && email_error().empty() && delivery_error().empty();
    });
    // --8<-- [end:validation]

    // --8<-- [start:fields]
    const auto name_label = aqr::label("Name");
    const auto email_label = aqr::label("Email");
    const auto size_label = aqr::label("Size");
    const auto quantity_label = aqr::label("Quantity");
    const auto delivery_label = aqr::label("Delivery");

    const auto name_field =
        aqr::text_input(name)
            .labelled_by(name_label)
            .accessible_description(name_error);

    const auto email_field =
        aqr::text_input(email)
            .placeholder("name@example.com")
            .labelled_by(email_label)
            .accessible_description(email_error);

    const auto size_field =
        aqr::select(size, std::vector<std::string>{"Small", "Medium", "Large"})
            .labelled_by(size_label);

    const auto quantity_field =
        aqr::number_input(quantity)
            .min(1)
            .max(20)
            .step_buttons()
            .labelled_by(quantity_label);

    const auto delivery_field =
        aqr::date_picker(delivery)
            .placeholder("Choose a day")
            .labelled_by(delivery_label)
            .accessible_description(delivery_error);

    const auto with_error = [attempted](aqr::element field, std::function<std::string()> error) {
        return aqr::column(field, error_text(error, attempted)).spacing(4);
    };

    const auto fields =
        aqr::grid(
            aqr::grid_row(name_label, with_error(name_field, name_error)),
            aqr::grid_row(email_label, with_error(email_field, email_error)),
            aqr::grid_row(size_label, size_field),
            aqr::grid_row(quantity_label, quantity_field),
            aqr::grid_row(delivery_label, with_error(delivery_field, delivery_error))
        )
            .column_spacing(12)
            .row_spacing(8);
    // --8<-- [end:fields]

    // --8<-- [start:submit]
    const auto submit = aqr::button("Place order").on_click([=] {
        attempted.set(true);

        if (!valid()) {
            return;
        }

        const auto order = std::format("{} {}", quantity(), size());
        const auto day = *delivery();
        result.set(std::format("Ordered {} for {}, delivered on {:%F}.", order, name(), day));
    });
    // --8<-- [end:submit]

    // --8<-- [start:actions]
    const auto clear = [=] {
        name.set("");
        email.set("");
        attempted.set(false);
        result.set("");
    };

    const aqr::size_group actions;

    const auto clear_button =
        aqr::button("Clear")
            .on_click(clear)
            .width_group(actions);

    const auto submit_button =
        submit.width_group(actions);

    const auto buttons =
        aqr::row(
            clear_button,
            submit_button
        )
            .spacing(8);
    // --8<-- [end:actions]

    const auto confirmation =
        aqr::label([result] { return result(); })
            .wrap()
            .accessible_announcement([result] { return result(); });

    const auto content =
        aqr::column(
            fields,
            buttons,
            confirmation
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Order")
            .size(aqr::size{460, 420});
    return aqr::run(shown);
}
