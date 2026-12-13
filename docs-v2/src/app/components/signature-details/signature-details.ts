import { Component, computed, input } from '@angular/core';
import type { MemberDocumentation } from '../../models/documentation';
import type { Signature } from '../../models/specification';
import { Markdown } from '../markdown/markdown';
import { FormatReturns, FormatType } from '../reference-signature/format-type';
import { ReferenceSignature } from '../reference-signature/reference-signature';

@Component({
  selector: 'app-signature-details',
  imports: [Markdown, ReferenceSignature],
  templateUrl: './signature-details.html',
  styleUrl: './signature-details.css',
})
export class SignatureDetails {
  public readonly Signature = input.required<Signature>();
  public readonly Docs = input<MemberDocumentation>();

  protected readonly Parameters = computed(() => this.Signature().parameters.map(parameter => ({
    ...parameter,
    parts: FormatType(parameter.type),
    markdown: this.Docs()?.parameters.get(parameter.name ?? '...'),
  })));

  protected readonly Returns = computed(() => FormatReturns(this.Signature().returns));
}
