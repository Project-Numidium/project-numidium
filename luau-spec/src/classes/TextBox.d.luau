declare extern type TextBox extends Widget with
    Text: string
    read TextChanged: Signal<string>
end
