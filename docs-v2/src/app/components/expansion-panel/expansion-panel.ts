import { Component, input, model } from '@angular/core';

@Component({
  imports: [],
  selector: 'app-expansion-panel',
  styleUrl: './expansion-panel.css',
  templateUrl: './expansion-panel.html'
})
export class ExpansionPanel {
  public HasButtonHoverEffect = input<boolean>(true);
  public readonly ToggleLabel = input<string>();
  public readonly Open = model(false);

  public TogglePanel() {
    this.Open.update(value => !value);
  }
}
