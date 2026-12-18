declare extern type CameraMode with
    read Name: "Static" | "FirstPerson" | "ThirdPerson" | "Preview" | "Vanity"
    read Value: number
end
