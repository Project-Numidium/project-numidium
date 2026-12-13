import { Component, computed, input } from '@angular/core';
import { RouterLink } from '@angular/router';
import type { MemberGroup } from '../../models/reference';
import { FormatSignature, FormatType } from '../reference-signature/format-type';
import { ReferenceSignature } from '../reference-signature/reference-signature';

@Component({
  selector: 'app-reference-summary',
  imports: [RouterLink, ReferenceSignature],
  styleUrl: './reference-summary.css',
  templateUrl: './reference-summary.html',
})
export class ReferenceSummary {
  public readonly Group = input.required<MemberGroup>();
  public readonly Path = input.required<string>();

  protected readonly Rows = computed(() => this.Group().members.map(member => {
    if ('parameters' in member) {
      const signatures = [member, ...member.overloads ?? []];
      return { name: member.name, lines: signatures.map(signature => FormatSignature(signature)) };
    }
    const parts = 'type' in member ? [{ text: ': ' }, ...FormatType(member.type)] : [];
    return { name: member.name, lines: [parts] };
  }));
}
