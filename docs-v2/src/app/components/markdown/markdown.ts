import { Component, input } from '@angular/core';

@Component({
  selector: 'app-markdown',
  template: '@if (Content()) { <div class="markdown" [innerHTML]="Content()"></div> }',
})
export class Markdown {
  public readonly Content = input<string>();
}
